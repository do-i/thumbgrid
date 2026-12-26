#!/usr/bin/env python3
"""Create video copies with embedded covers using FFmpeg and ffprobe.

MP4, M4V, MOV and MKV keep their format; anything else becomes MKV, because it
cannot hold a cover. Symlinked and hard-linked files are skipped, and so are
videos that already have a cover, unless --copy-all or --replace-cover is given.
"""

import argparse
import codecs
import json
import math
import mimetypes
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from dataclasses import dataclass, field

VIDEO_SUFFIXES = {
    ".3gp", ".asf", ".avi", ".divx", ".flv", ".m2ts", ".m4v", ".mkv", ".mov",
    ".mp4", ".mpeg", ".mpg", ".mts", ".ogv", ".rm", ".rmvb", ".ts", ".vob",
    ".webm", ".wmv",
}
# containers trusted without a video suffix; ffprobe sees some format in almost any file
CONTAINERS = {"mp4", "matroska", "avi", "asf", "flv", "mpegts", "mpeg", "ogg", "rm"}
MP4_SUFFIXES = {".mp4", ".m4v", ".mov"}


def run(*args):
    command = [str(arg) for arg in args]
    result = subprocess.run(command, stdin=subprocess.DEVNULL, capture_output=True, text=True)
    if result.returncode:
        raise ValueError(result.stderr.strip() or f"{command[0]} exited with {result.returncode}")
    return result.stdout


def probe(path):
    return json.loads(run("ffprobe", "-v", "error", "-protocol_whitelist", "file",
                          "-show_streams", "-show_format", "-show_chapters", "-of", "json", "-i", path))


def is_cover(stream):
    """Same rule as thumbgrid: an attached picture, unnamed or with "cover" in its name."""
    if not stream.get("disposition", {}).get("attached_pic"):
        return False
    tags = {k.lower(): v for k, v in stream.get("tags", {}).items()}
    name = Path(tags.get("filename", "")).name
    return not name or "cover" in name.split(".")[0].lower()


def timestamp(value):
    if not re.fullmatch(r"(?:[0-9]+:)?(?:[0-9]{1,2}:)?[0-9]+(?:\.[0-9]+)?", value):
        raise argparse.ArgumentTypeError("use seconds or HH:MM:SS.sss")
    seconds = 0.0
    for component in value.split(":"):
        seconds = seconds * 60 + float(component)
    if not math.isfinite(seconds):
        raise argparse.ArgumentTypeError("timestamp is too large")
    return seconds


@dataclass
class Job:
    source: Path
    output: Path = None
    info: dict = None
    action: str = ""
    streams: list = field(default_factory=list)
    seconds: float = 0
    chapters: int = 0
    error: str = ""
    skipped: str = ""
    note: str = ""


def is_text(path):
    with open(path, "rb") as file:
        head = file.read(4096)
    if not head or b"\0" in head:
        return False
    try:
        codecs.getincrementaldecoder("utf-8")().decode(head)  # tolerates a cut last character
    except UnicodeDecodeError:
        return False
    return True


def container_suffix(path, info):
    """Suffix for the output, from the contents: keep the format if it can hold a cover."""
    suffix = path.suffix.lower()
    formats = info["format"]["format_name"].split(",")
    if "mp4" in formats:
        brand = info["format"].get("tags", {}).get("major_brand", "").strip().lower()
        if suffix in MP4_SUFFIXES:
            return path.suffix
        if not brand.startswith("3g"):
            return ".mov" if brand == "qt" else ".mp4"
    return path.suffix if suffix == ".mkv" and "matroska" in formats else ".mkv"


def examine(path, explicit):
    """Look at the contents. Returns (ffprobe info, reason it is not a video); neither
    for files of a directory that do not claim to be a video and are not one."""
    kind = mimetypes.guess_type(path.name)[0] or ""
    claims_video = explicit or path.suffix.lower() in VIDEO_SUFFIXES or kind.startswith("video/")
    if not claims_video and kind.startswith(("image/", "audio/", "text/", "font/")):
        return None, ""
    if is_text(path):  # e.g. TypeScript, which shares .ts with MPEG transport streams
        return None, "not a video (text file)" if claims_video else ""
    try:
        info = probe(path)
    except ValueError:
        if claims_video:
            raise  # a damaged video is a failure, not a skip
        return None, ""
    formats = info["format"]["format_name"].split(",")
    image = any(name.endswith("_pipe") or name in {"image2", "gif", "apng", "ico", "tty"} for name in formats)
    video = any(s.get("codec_type") == "video" and not s.get("disposition", {}).get("attached_pic")
                for s in info["streams"])
    if image or not video or (not claims_video and not CONTAINERS.intersection(formats)):
        return None, "no video in this file" if claims_video else ""
    return info, ""


def plan(source, args):
    directory = source.is_dir()
    if directory and not args.output_dir:
        raise ValueError("directory input requires --output-dir")
    if directory and args.output_dir.is_relative_to(source):
        raise ValueError("--output-dir must be outside the input directory")
    if directory and (args.image or args.preview):
        raise ValueError("--image and --preview require a single video")
    entries = source.rglob("*") if directory and args.recursive else (
        source.iterdir() if directory else [source])
    jobs = []
    for path in sorted(entries):
        job = Job(path)
        if path.is_file():
            try:
                job.info, job.skipped = examine(path, not directory)
                if not job.info and not job.skipped:
                    continue
                if path.is_symlink():
                    job.skipped = "symbolic link"
                elif path.stat().st_nlink > 1:
                    job.skipped = "hard link"
            except (OSError, ValueError) as error:
                job.error = str(error)
        elif path.is_symlink() and not path.exists() and path.suffix.lower() in VIDEO_SUFFIXES:
            job.skipped = "broken symbolic link"
        else:
            continue
        if job.info and not job.skipped:
            relative = path.relative_to(source) if directory else Path(path.name)
            suffix = container_suffix(path, job.info)
            # a changed suffix means thumbgrid would not find the cover in the file as it is
            if (suffix.lower() == path.suffix.lower() and any(map(is_cover, job.info["streams"]))
                    and not (args.copy_all or args.replace_cover or args.preview)):
                job.skipped = "already has a cover"
                jobs.append(job)
                continue
            if args.preview:
                job.output = args.preview
            elif args.output_dir:
                job.output = args.output_dir / relative.with_suffix(suffix)
            else:
                job.output = path.with_name(path.stem + ".cover" + suffix)
            if args.skip_existing and job.output.is_file():
                job.skipped = f"output exists: {job.output}"
        jobs.append(job)
    if not jobs:
        raise ValueError("no video inputs found")
    return jobs


def conflicts(jobs):
    destinations = {}
    problems = []
    for job in jobs:
        if not job.output:
            continue
        destinations.setdefault(job.output.resolve(), []).append(job.source)
        if job.skipped:
            continue
        if os.path.lexists(job.output):
            problems.append(f"Existing destination: {job.output}")
        for parent in job.output.parents:
            if os.path.lexists(parent) and not parent.is_dir():
                problems.append(f"Destination parent is not a directory: {parent}")
                break
    for path, sources in destinations.items():
        if len(sources) > 1:
            problems.append(f"Collision at {path}: " + ", ".join(map(str, sources)))
        for parent in path.parents:
            if parent in destinations:
                problems.append(f"Conflicting destinations: {parent} and {path}")
                break
    return list(dict.fromkeys(problems))


def inspect(job, args):
    info = job.info
    streams = info["streams"]
    covers = [stream for stream in streams if is_cover(stream)]
    job.streams = [stream for stream in streams if not is_cover(stream)]
    video = next((s for s in job.streams if s.get("codec_type") == "video" and
                  not s.get("disposition", {}).get("attached_pic")), None)
    if video is None:
        raise ValueError("no video stream")
    job.chapters = len(info.get("chapters", []))
    remux = job.output.suffix.lower() == ".mkv" and job.source.suffix.lower() != ".mkv"
    data = [s.get("codec_tag_string", "?") for s in streams if s.get("codec_type") in (None, "data")]
    # chapters and timecode are written again by FFmpeg, anything else is lost in MKV
    lost = [tag for tag in data if tag not in {"text", "tmcd"}]
    if lost and job.output.suffix.lower() == ".mkv" and not args.preview:
        job.note = f"data tracks not supported by MKV are dropped: {', '.join(lost)}"
    if args.preview:
        job.action = "Preview"
    elif covers and not args.replace_cover:
        job.action = "Remux (keep cover)" if remux else "Copy as-is"
        job.streams = streams
        return
    else:
        job.action = "Remux + embed" if remux else "Embed cover"
    if not args.image:
        if args.at is not None:
            job.seconds = args.at
        else:
            duration = video.get("duration", info["format"].get("duration"))
            if duration in (None, "N/A") or not math.isfinite(float(duration)) or float(duration) <= 0:
                raise ValueError("duration unavailable. Specify --at for this file")
            job.seconds = float(duration) * 0.30


def make_cover(job, args, cover):
    if args.image:
        source = ["-i", args.image, "-map", "0:v:0"]
    else:
        video = next(s for s in job.streams if s.get("codec_type") == "video" and
                     not s.get("disposition", {}).get("attached_pic"))
        source = ["-ss", f"{job.seconds:.6f}", "-i", job.source, "-map", f"0:{video['index']}"]
    run("ffmpeg", "-loglevel", "error", "-nostdin", "-protocol_whitelist", "file",
        *source, "-an", "-sn", "-dn", "-frames:v", "1", "-vf",
        "scale='min(640,iw)':'min(640,ih)':force_original_aspect_ratio=decrease", "-q:v", "3", "-update", "1", cover)
    if not cover.is_file():
        raise ValueError("no frame at the requested timestamp")


def boxes(data):
    """Split MP4 box contents into (type, payload) pairs."""
    result = []
    position = 0
    while position + 8 <= len(data):  # QuickTime may end a list with four zero bytes
        size, kind = struct.unpack_from(">I4s", data, position)
        header = 8
        if size == 1 and position + 16 <= len(data):
            size, header = struct.unpack_from(">Q", data, position + 8)[0], 16
        elif size == 0:
            size = len(data) - position
        if size < header or position + size > len(data):
            raise ValueError("damaged MP4 header")
        result.append((kind, data[position + header:position + size]))
        position += size
    return result


def pack(children):
    return b"".join(struct.pack(">I4s", len(payload) + 8, kind) + payload for kind, payload in children)


def add_cover_box(moov, picture):
    """Put the JPEG in moov/udta/meta/ilst/covr, keeping every other box as it is."""
    children = boxes(moov)
    udta = next((i for i, box in enumerate(children) if box[0] == b"udta"), None)
    items = boxes(children[udta][1]) if udta is not None else []
    handler = (b"hdlr", bytes(8) + b"mdirappl" + bytes(9))
    meta = None
    for i, (kind, payload) in enumerate(items):
        # a full box: four bytes of version and flags come before the children
        if kind == b"meta" and payload[:4] == bytes(4) and (b"hdlr" in payload[:12]):
            if any(k == b"hdlr" and p[8:12] == b"mdir" for k, p in boxes(payload[4:])):
                meta = i
                break
    parts = boxes(items[meta][1][4:]) if meta is not None else [handler]
    ilst = next((i for i, box in enumerate(parts) if box[0] == b"ilst"), None)
    tags = [box for box in boxes(parts[ilst][1]) if box[0] != b"covr"] if ilst is not None else []
    tags.append((b"covr", pack([(b"data", struct.pack(">II", 13, 0) + picture)])))  # 13 = JPEG

    def put(target, index, box):
        if index is None:
            target.append(box)
        else:
            target[index] = box
    put(parts, ilst, (b"ilst", pack(tags)))
    put(items, meta, (b"meta", bytes(4) + pack(parts)))
    put(children, udta, (b"udta", pack(items)))
    return pack([(b"moov", pack(children))])


def find_moov(file):
    """Offset, header size and size of moov, or None if the layout cannot be edited in place."""
    end = file.seek(0, os.SEEK_END)
    position = 0
    found = []
    while position < end:
        file.seek(position)
        head = file.read(16)
        if len(head) < 8:
            return None
        size, kind = struct.unpack_from(">I4s", head)
        header = 8
        if size == 1 and len(head) == 16:
            size, header = struct.unpack_from(">Q", head, 8)[0], 16
        # size 0 means "up to the end of the file", so nothing may be appended
        if size < header or position + size > end or kind == b"moof":
            return None
        if kind == b"moov":
            found.append((position, header, size))
        position += size
    return found[0] if len(found) == 1 else None


def embed_in_place(source, output, picture):
    """Copy the file and change only its header. The media data keeps its position, so
    every track, chapter and tag survives. Returns False if the layout does not allow it."""
    with open(source, "rb") as file:
        moov = find_moov(file)
        if not moov:
            return False
        offset, header, size = moov
        file.seek(offset + header)
        content = file.read(size - header)
    kinds = {kind for kind, _ in boxes(content)}
    if kinds & {b"mvex", b"cmov"}:  # fragmented or compressed
        return False
    replacement = add_cover_box(content, picture)
    shutil.copyfile(source, output)
    with open(output, "r+b") as file:
        if file.seek(0, os.SEEK_END) == offset + size:
            file.truncate(offset)
        else:
            file.seek(offset + 4)
            file.write(b"free")
        file.seek(0, os.SEEK_END)
        file.write(replacement)
    return True


def flatten(job, output):
    """Rewrite a fragmented MP4 as a plain one, whose header can then be edited."""
    command = ["ffmpeg", "-loglevel", "error", "-nostdin", "-protocol_whitelist", "file", "-i", job.source]
    for stream in job.streams:
        if stream.get("codec_type") not in (None, "data"):
            command.extend(["-map", f"0:{stream['index']}"])
    run(*command, "-map_metadata", "0", "-map_chapters", "0", "-c", "copy",
        "-f", "mov" if output.suffix.lower() == ".mov" else "mp4", output)


def embed_mp4(job, output, cover):
    picture = cover.read_bytes()
    if embed_in_place(job.source, output, picture):
        return
    flat = output.parent / f"flat{output.suffix}"
    flatten(job, flat)
    if not embed_in_place(flat, output, picture):
        raise ValueError("unsupported MP4 layout")
    flat.unlink()


def remux(job, output, cover):
    """Write an MKV, with the cover as an attachment."""
    command = ["ffmpeg", "-loglevel", "error", "-nostdin", "-protocol_whitelist", "file",
               "-fflags", "+genpts", "-i", job.source]
    attachments = []
    subtitles = []
    for stream in job.streams:
        if stream.get("codec_type") in (None, "data"):
            continue
        if stream.get("disposition", {}).get("attached_pic"):
            tags = {key.lower(): value for key, value in stream.get("tags", {}).items()}
            formats = {"mjpeg": (".jpg", "image/jpeg"), "png": (".png", "image/png")}
            if stream.get("codec_name") not in formats:
                raise ValueError(f"cannot preserve attached picture stream {stream['index']}")
            suffix, mime = formats[stream["codec_name"]]
            picture = output.parent / f"attachment-{stream['index']}{suffix}"
            run("ffmpeg", "-v", "error", "-protocol_whitelist", "file", "-i", job.source,
                "-map", f"0:{stream['index']}", "-c", "copy", "-frames:v", "1", "-update", "1", picture)
            tags.setdefault("filename", "cover" + suffix)
            tags.setdefault("mimetype", mime)
            attachments.append((picture, tags))
        else:
            command.extend(["-map", f"0:{stream['index']}"])
            if stream["codec_type"] == "subtitle":
                subtitles.append(stream.get("codec_name"))
    command.extend(["-map_metadata", "0", "-map_chapters", "0", "-c", "copy"])
    for index, codec in enumerate(subtitles):
        if codec == "mov_text":  # MKV has no such format
            command.extend([f"-c:s:{index}", "srt"])
    if cover:
        attachments.append((cover, {"mimetype": "image/jpeg", "filename": "cover.jpg"}))
    index = sum(s.get("codec_type") == "attachment" for s in job.streams)
    for picture, tags in attachments:
        command.extend(["-attach", picture])
        for key, value in tags.items():
            command.extend([f"-metadata:s:t:{index}", f"{key}={value}"])
        index += 1
    run(*command, "-f", "matroska", output)


def verify(job, output, new_cover):
    info = probe(output)
    actual = info["streams"]
    covers = [stream for stream in actual if is_cover(stream)]
    expected_covers = sum(is_cover(stream) for stream in job.streams) + int(new_cover)
    if not covers or len(covers) != expected_covers:
        raise ValueError("the expected embedded cover was not found")
    # Muxers may reorder tracks. Check the full multiset of non-cover streams, except
    # data tracks, which hold chapters and timecode and are rebuilt when remuxing.
    def signatures(streams):
        mkv = output.suffix.lower() == ".mkv"
        return sorted((s["codec_type"], "subrip" if mkv and s.get("codec_name") == "mov_text"
                       else s.get("codec_name", ""),
                       bool(s.get("disposition", {}).get("attached_pic")))
                      for s in streams if not is_cover(s) and s.get("codec_type") not in (None, "data"))
    if signatures(actual) != signatures(job.streams):
        raise ValueError("the output stream types or codecs differ from the input")
    if len(info.get("chapters", [])) != job.chapters:
        raise ValueError("the output chapter count differs from the input")
    if new_cover:
        stream = covers[0]
        if stream.get("disposition", {}).get("attached_pic"):
            run("ffmpeg", "-v", "error", "-xerror", "-protocol_whitelist", "file",
                "-i", output, "-map", f"0:{stream['index']}", "-frames:v", "1", "-f", "null", "-")


def execute(job, args):
    job.output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix=".video-cover-", dir=job.output.parent) as directory:
        scratch = Path(directory)
        output = scratch / job.output.name
        if args.preview:
            make_cover(job, args, output)
        elif job.action == "Copy as-is":
            shutil.copy2(job.source, output)
            verify(job, output, False)
        else:
            cover = None
            if job.action != "Remux (keep cover)":
                cover = scratch / "cover.jpg"
                make_cover(job, args, cover)
            if cover and output.suffix.lower() in MP4_SUFFIXES:
                embed_mp4(job, output, cover)
            else:
                remux(job, output, cover)
            verify(job, output, cover is not None)
            shutil.copystat(job.source, output)
        # Publish atomically without overwriting a destination created after pre-scan.
        os.link(output, job.output)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("input", type=Path, help="video file or directory")
    parser.add_argument("--output-dir", type=Path, help="output root, required for directory input")
    parser.add_argument("--recursive", action="store_true", help="include subdirectories")
    parser.add_argument("--dry-run", action="store_true", help="show planned paths and actions without writing")
    existing = parser.add_mutually_exclusive_group()
    existing.add_argument("--copy-all", action="store_true",
                          help="also copy videos that already have a cover, for a full set in the output")
    existing.add_argument("--replace-cover", action="store_true", help="replace the cover in the output copy")
    parser.add_argument("--skip-existing", action="store_true",
                        help="skip videos whose output exists, to resume an earlier run")
    parser.add_argument("--preview", type=Path, metavar="JPEG", help="export only the candidate JPEG")
    choice = parser.add_mutually_exclusive_group()
    choice.add_argument("--at", type=timestamp, help="frame timestamp in seconds or HH:MM:SS.sss (default 30%%)")
    choice.add_argument("--image", type=Path, help="use an existing image for a single video")
    args = parser.parse_args()
    try:
        for tool in ("ffmpeg", "ffprobe"):
            if not shutil.which(tool):
                raise ValueError(f"{tool} is required and must be on PATH")
        if args.output_dir:
            args.output_dir = args.output_dir.resolve()
        if args.preview:
            if args.preview.suffix.lower() not in {".jpg", ".jpeg"}:
                raise ValueError("--preview requires a .jpg or .jpeg destination")
            if args.output_dir:
                raise ValueError("--preview and --output-dir cannot be combined")
            args.preview = args.preview.absolute()
        if args.image:
            args.image = args.image.resolve(strict=True)
        source = args.input.absolute()  # not resolved: a symlinked video must be recognised
        if source.is_dir() or not source.is_symlink():
            source = source.resolve(strict=True)
        jobs = plan(source, args)
        problems = conflicts(jobs)
        if problems:
            print("\n".join(problems), file=sys.stderr)
            print("Batch aborted before writing any files.", file=sys.stderr)
            return 1
        for job in jobs:
            if job.skipped:
                print(f"{'Skipped':20} {job.source}: {job.skipped}")
                continue
            try:
                if job.error:
                    raise ValueError(job.error)
                inspect(job, args)
                detail = ""
                if job.action in {"Preview", "Embed cover", "Remux + embed"}:
                    detail = f" ({args.image or f'{job.seconds:.3f}s'})"
                print(f"{job.action:20} {job.source} -> {job.output}{detail}")
                if job.note:
                    print(f"{'Note':20} {job.source}: {job.note}")
            except (OSError, ValueError) as error:
                job.error = str(error)
                print(f"Cannot plan {job.source}: {error}", file=sys.stderr)
        skipped = sum(bool(job.skipped) for job in jobs)
        if args.dry_run:
            failed = sum(bool(job.error) for job in jobs)
            print(f"\nPre-scan: {len(jobs)} inputs, {skipped} skipped, {failed} errors. No files written.")
            return int(bool(failed))
        print("\nResults", flush=True)
        verified = 0
        for job in jobs:
            if job.skipped:
                continue
            if not job.error:
                try:
                    execute(job, args)
                    verified += 1
                    print(f"Verified  {job.source} -> {job.output} ({job.action})", flush=True)
                    continue
                except (OSError, ValueError) as error:
                    job.error = str(error)
            print(f"Failed    {job.source}: {job.error}", flush=True)
        failed = len(jobs) - verified - skipped
        print(f"\nInputs found       {len(jobs)}\nOutputs verified   {verified}")
        print(f"Skipped            {skipped}\nFailed             {failed}")
        print(f"Batch complete     {'No' if failed else 'Yes'}")
        return int(bool(failed))
    except (OSError, ValueError) as error:
        print(error, file=sys.stderr)
        return 1


if __name__ == "__main__":
    sys.exit(main())

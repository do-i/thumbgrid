#include "support/thumbgrid_test_support.h"

#include <clocale>

#include "gui/overlays/videocontrolsproxy.h"
#include "gui/viewers/viewerwidget.h"

// A newly opened video starts looping or not as the settings say; with "remember" on, the user's last toggle wins.
// A slideshow never loops and does not overwrite that choice.

class VideoLoopDefaultAndRememberedChoiceTest : public QObject {
    Q_OBJECT

private slots:
    void aNewVideoStartsWithTheConfiguredLoopState();
};

void VideoLoopDefaultAndRememberedChoiceTest::aNewVideoStartsWithTheConfiguredLoopState() {
    // see test_video_clip_plays_inside_its_range.cpp: mpv needs xcb or no display
    const bool xcb = QGuiApplication::platformName() == QLatin1String("xcb");
    if(!xcb && (qEnvironmentVariableIsSet("DISPLAY") || qEnvironmentVariableIsSet("WAYLAND_DISPLAY")))
        QSKIP("Needs QT_QPA_PLATFORM=xcb, or offscreen with DISPLAY/WAYLAND_DISPLAY unset.");
    std::setlocale(LC_NUMERIC, "C");
    settings->setPlayVideoSounds(false);
    settings->setVideoLoopByDefault(false);
    settings->setRememberVideoLoop(false);

    ViewerWidget viewer;
    auto controls = viewer.findChild<VideoControlsProxyWrapper *>();
    QVERIFY(controls);
    controls->show();
    QWidget *button = controls->findChild<QWidget *>("loopButton");
    QVERIFY(button);
    const auto looping = [button] { return button->property("checked").toBool(); };
    const auto open = [&viewer] { viewer.showVideo("/nonexistent/video.mp4"); };
    const auto apply = [](bool byDefault, bool remember) {
        settings->setVideoLoopByDefault(byDefault);
        settings->setRememberVideoLoop(remember);
        emit settings->settingsChanged();
    };

    open();
    QVERIFY2(!looping(), "Loop is off unless configured.");
    apply(true, false);
    open();
    QVERIFY2(looping(), "The default turns loop on.");

    // not remembering: a toggle lasts for that video only
    viewer.toggleVideoLoop();
    QVERIFY(!looping());
    open();
    QVERIFY(looping());

    // remembering: the toggle carries over, over the default
    apply(true, true);
    open();
    QVERIFY2(looping(), "Nothing to remember yet.");
    viewer.toggleVideoLoop();
    open();
    QVERIFY2(!looping(), "Loop turned off stays off.");
    viewer.toggleVideoLoop();
    apply(false, true);
    open();
    QVERIFY2(looping(), "Loop turned on stays on.");

    // a slideshow turns it off, and the choice returns afterwards
    viewer.setLoopPlayback(false);
    QVERIFY(!looping());
    open();
    QVERIFY2(!looping(), "A slideshow video must end so the slideshow can move on.");
    viewer.setLoopPlayback(true);
    open();
    QVERIFY(looping());

    // turning "remember" off forgets the choice
    apply(false, false);
    apply(false, true);
    open();
    QVERIFY(!looping());
}

TG_BEHAVIOR_TEST_MAIN(VideoLoopDefaultAndRememberedChoiceTest)

#include "test_video_loop_default_and_remembered_choice.moc"

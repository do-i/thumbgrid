#pragma once

#include <QDebug>
#include <QColor>
#include <QPalette>
#include <cstdint>

class QSettings;

enum ColorSchemes : std::uint8_t {
    COLORS_SYSTEM,
    COLORS_LIGHT,
    COLORS_BLACK,
    COLORS_DARK,
    COLORS_DARKBLUE,
    COLORS_CUSTOM,
    // 6 is reserved: an interim build stored COLORS_CUSTOM there and
    // normalizedThemeTid() still folds 5/6 into COLORS_CUSTOM.
    COLORS_LIGHT_YELLOW = 7
};

struct BaseColorScheme {
    int tid;
    QColor background;
    QColor background_fullscreen;
    QColor text;
    QColor icons;
    QColor widget;
    QColor widget_border;
    QColor accent;
    QColor folderview;
    QColor folderview_topbar;
    QColor folderview_label_bg;
    QColor folderview_selection;
    QColor folderview_parent_icon;
    QColor folderview_selected_label_bg;
    QColor folderview_cell_bg;
    QColor scrollbar;
    QColor overlay_text;
    QColor overlay;
    // Settings dialog shortcuts table (optional; derived when absent)
    QColor table_bg;
    QColor table_bg_alt;
    QColor table_header;
    QColor table_text;
    QColor table_border;
    // Text viewer syntax colors (optional; the built-in dark/light palette when absent)
    QColor syntax_comment;
    QColor syntax_keyword;
    QColor syntax_string;
    QColor syntax_number;
    QColor syntax_meta;
};

class ColorScheme {
public:
    ColorScheme();
    ColorScheme(BaseColorScheme base);
    void setBaseColors(BaseColorScheme base);
    // Identity of the colors that get baked into generated thumbnail pixmaps
    // (folder icons and file-type icons). When this changes those cached
    // pixmaps are stale and must be regenerated.
    QString bakedThumbnailSignature() const;
    // index of theme name
    int tid;
    // base
    QColor background;
    QColor background_fullscreen;
    QColor text;
    QColor icons;
    QColor widget;
    QColor widget_border;
    QColor accent;
    QColor folderview;
    QColor folderview_topbar;
    QColor folderview_label_bg;
    QColor folderview_selection;
    QColor folderview_parent_icon;
    QColor folderview_selected_label_bg;
    QColor folderview_cell_bg;
    QColor scrollbar;
    QColor scrollbar_hover;
    // scrollbar handle forced to stand out from the view it scrolls
    QColor scrollbar_handle;
    QColor scrollbar_handle_idle;
    // the same for scrollbars elsewhere (dialogs, text viewer, lists, tables)
    QColor scrollbar_generic;
    QColor scrollbar_generic_hover;
    QColor overlay_text;
    QColor overlay;
    // extended
    QColor text_hc2;
    QColor text_hc;
    QColor text_lc;
    QColor text_lc2;
    QColor button;
    QColor button_hover;
    QColor button_pressed;
    QColor panel_button;
    QColor panel_button_hover;
    QColor panel_button_pressed;
    QColor folderview_hc;
    QColor folderview_hc2;
    QColor folderview_button_hover;
    QColor folderview_button_pressed;
    QColor input_field_focus;
    // Settings dialog shortcuts table
    QColor table_bg;
    QColor table_bg_alt;
    QColor table_header;
    QColor table_text;
    QColor table_border;
    // Text viewer syntax colors, always valid
    QColor syntax_comment;
    QColor syntax_keyword;
    QColor syntax_string;
    QColor syntax_number;
    QColor syntax_meta;

private:
    void createColorVariants();
};

class ThemeStore {
public:
    static ColorScheme colorScheme(ColorSchemes name);
    // Reads a [Colors] group into a BaseColorScheme. Keys that are absent are
    // left invalid so ColorScheme::setBaseColors() computes their variant.
    static BaseColorScheme parseColors(QSettings &settings, int tid);

private:
    static BaseColorScheme loadTheme(const QString &path, int tid);
};

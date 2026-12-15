#include "colors.h"
#include "config.h"
#include "power_manager.h"
#include "screen.h"

Screen& Screen::getInstance(){
    PowerManager& pm = PowerManager::getInstance();
    Configuration& config = Configuration::getInstance();
    static Screen instance(pm.get_tft(), config.get_number_lines());
    return instance;
}

const unsigned char airplane_bitmap[] PROGMEM = {
    0x00, 0x18, 0x00, // ...........##...........
    0x00, 0x3c, 0x00, // ..........####..........
    0x00, 0x3c, 0x00, // ..........####..........
    0x00, 0x3c, 0x00, // ..........####..........
    0x00, 0x3c, 0x00, // ..........####..........
    0x00, 0xff, 0x00, // ........########........
    0x01, 0xff, 0x80, // .......##########.......
    0x03, 0xff, 0xc0, // ......############......
    0x07, 0xff, 0xe0, // .....##############.....
    0x0f, 0xff, 0xf0, // ....################....
    0x1f, 0xff, 0xf8, // ...##################...
    0x3f, 0x3c, 0xfc, // ..######..####..######..
    0x7c, 0x3c, 0x3e, // .#####....####....#####.
    0x00, 0x3c, 0x00, // ..........####..........
    0x00, 0x3c, 0x00, // ..........####..........
    0x00, 0x3c, 0x00, // ..........####..........
    0x00, 0x7e, 0x00, // ..........####..........
    0x00, 0xFF, 0x00, // ........########........
    0x01, 0xe7, 0x80, // .......####...###.......
    0x03, 0x83, 0xc0, // ......###......###......
    0x07, 0x00, 0xe0, // .....###........###.....
};

const uint8_t wheelchair_bitmap[] PROGMEM = {
    0x00, 0xe0, 0x00, // ........###.............
    0x01, 0xf0, 0x00, // .......#####............
    0x01, 0xf0, 0x00, // .......#####............
    0x01, 0xf0, 0x00, // .......#####............
    0x00, 0xe0, 0x00, // ........###.............
    0x00, 0x40, 0x00, // .........#..............
    0x00, 0x00, 0x00, // .........##########.....
    0x00, 0x7f, 0xe0, // .........#..............
    0x00, 0x40, 0x00, // .........#..............
    0x01, 0xf0, 0x00, // .......#####............
    0x02, 0x48, 0x00, // ......#..#..#...........
    0x04, 0x37, 0x00, // .....#...######.........
    0x08, 0x03, 0x00, // ....#.........##........
    0x10, 0xe1, 0x00, // ...#....###....#........
    0x11, 0xf1, 0x80, // ...#...#####...##.......
    0x11, 0xf1, 0x80, // ...#...#####...##.......
    0x11, 0xf1, 0x40, // ...#...#####...#.#......
    0x10, 0xe1, 0x20, // ...#....###....#..#.....
    0x08, 0x02, 0x10, // ....#.........#....#....
    0x04, 0x04, 0x08, // .....#.......#......#...
    0x02, 0x08, 0x00, // ......#.....#...........
    0x01, 0xf0, 0x00, // .......#####............
    0x00, 0x00, 0x00, // ........................
};

const uint8_t wheelchair_line_bitmap[] PROGMEM = {
    0x00, 0xe0, 0x00, // ........###.............
    0x01, 0xf0, 0x00, // .......#####............
    0x01, 0xf0, 0x00, // .......#####............
    0x01, 0xf0, 0x00, // .......#####............
    0x00, 0xe0, 0x00, // ........###.............
    0x00, 0x40, 0x00, // .........#..............
    0x00, 0x00, 0x00, // .........##########.....
    0x00, 0x7f, 0xe0, // .........#..............
    0x00, 0x40, 0x00, // .........#..............
    0x01, 0xf0, 0x00, // .......#####............
    0x02, 0x48, 0x00, // ......#..#..#...........
    0x04, 0x37, 0x00, // .....#...######.........
    0x08, 0x03, 0x00, // ....#.........##........
    0x10, 0xe1, 0x00, // ...#....###....#........
    0x11, 0xf1, 0x80, // ...#...#####...##.......
    0x11, 0xf1, 0x80, // ...#...#####...##.......
    0x11, 0xf1, 0x40, // ...#...#####...#.#......
    0x10, 0xe1, 0x20, // ...#....###....#..#.....
    0x08, 0x02, 0x10, // ....#.........#....#....
    0x04, 0x04, 0x08, // .....#.......#......#...
    0x02, 0x08, 0x00, // ......#.....#...........
    0x01, 0xf0, 0x00, // .......#####............
    0x1f, 0xff, 0xf8, // ...##################...
};

Screen::Screen(TFT_eSPI& tft, int cnt_rows)
: _tft(tft),
  px_max_width_name_text(0),
  px_max_width_countdown_text(0),
  px_separate_line_height(3),
  px_margin_lines(2),
  number_text_lines(TEXT_ROWS_PER_MONITOR),
  px_margin(8),
  px_min_text_sprite(std::numeric_limits<int>::max()),
  middle_sprite(&tft),
  name_sprite(&tft),
  countdown_sprite(&tft),
  line_sprite(&tft),
  calc_sprite(&tft) {
    SetRowCount(cnt_rows);
    this->internal_mutex = xSemaphoreCreateRecursiveMutex();
}

BaseType_t Screen::acquire() {
    return xSemaphoreTakeRecursive(this->internal_mutex, portMAX_DELAY);
}

void Screen::release() {
    if (this->internal_mutex != NULL) {
        xSemaphoreGiveRecursive(this->internal_mutex);
    }
}

void Screen::SetRowCount(int num_rows){
    if (num_rows <= 0) {
        num_rows = 1;
    }
    if (cnt_rows != num_rows){
        clear();
        cnt_rows = num_rows;
        vec_scrolls_coords.resize(cnt_rows, std::vector<int>(number_text_lines, 0));
        vec_init_scrolls_coords.resize(cnt_rows, std::vector<bool>(number_text_lines, false));
        scroll_states.resize(cnt_rows, std::vector<ScrollState>(number_text_lines, ScrollState::WAIT_BEFORE));
        scroll_timestamps.resize(cnt_rows, std::vector<uint32_t>(number_text_lines, 0));
    }
}

void Screen::SetRows(const std::vector<ScreenEntity>& vec_screen_entity) {
    // Calculate the sizes before rendering and take the max of each row
    const GFXfont* p_font = &FreeSansBold24pt7b;
    std::vector<int> sizes_name;
    std::vector<int> sizes_countdown;
    for (size_t i = 0; i < vec_screen_entity.size(); ++i) {
        if (i > cnt_rows - 1) {
            return;
        }
        const ScreenEntity& monitor = vec_screen_entity[i];
        
        // Calculate max Sides text block size.
        sizes_name.push_back(CalculateFontWidth_px(p_font, monitor.right_txt));
        sizes_countdown.push_back(CalculateFontWidth_px(p_font, monitor.left_txt));
    }
    if (sizes_name.size() > 0) {
        SetMaxNameTextWidth_px(*std::max_element(sizes_name.begin(), sizes_name.end()));
    }
    if (sizes_countdown.size() > 0) {
        SetMaxCountdownTextWidth_px(*std::max_element(sizes_countdown.begin(), sizes_countdown.end()));
    }
        
    for (size_t i = 0; i < vec_screen_entity.size(); ++i) {
        DrawRow(vec_screen_entity[i], i);
    }
}

void Screen::DrawRow(const ScreenEntity& monitor, int idx_row) {
    if (idx_row > cnt_rows - 1) {
        return;
    }
    const GFXfont* p_font = &FreeSansBold24pt7b;
    // Draw Text;
    DrawName(monitor.right_txt, idx_row, p_font);
    DrawCountdown(monitor.left_txt, idx_row, p_font);
    DrawMiddleText(monitor.lines, monitor.is_barrier_free, monitor.has_folding_ramp, monitor.is_airport, idx_row);

    // Draw Separet Lines
    drawLines();
}

String Screen::ConvertGermanToLatin(const String& input) {
    String output;
    output.reserve(input.length());
    for (int i = 0; i < input.length(); ++i) {
        char c = input[i];
        // Handle multi-byte UTF-8 sequences
        if (c == 0xC3) {
            // UTF-8 German umlauts
            char next = input[i + 1];
            if (next == 0xA4) { output += "ae"; i++; } // ä
            else if (next == 0x84) { output += "AE"; i++; } // Ä
            else if (next == 0xB6) { output += "oe"; i++; } // ö
            else if (next == 0x96) { output += "OE"; i++; } // Ö
            else if (next == 0xBC) { output += "ue"; i++; } // ü
            else if (next == 0x9C) { output += "UE"; i++; } // Ü
            else if (next == 0x9F) { output += "ss"; i++; } // ß
            else { output += c; }
            continue;
        } else if(c == 0xC2) {
            char next = input[i + 1];
            if (next == 0xA0) { output += " "; i++; } // HTML Non Breaking Space
            else { output += c; }
            continue;
        }
        output += c;
    }
    return output;
}

int Screen::GetNumberRows(){
    return cnt_rows;
}

void Screen::DrawCenteredText(const String& text){
    const GFXfont* p_font = &FreeSansBold12pt7b;

    // Calculate dimensions
    auto& vec_scroll_cord = vec_scrolls_coords[0];
    auto& is_init_cords = vec_init_scrolls_coords[0];
    int px_height_font = CalculatefontHeight_px(p_font);
    int px_width = _tft.width() - px_margin * 2;

    SetMinTextSprite_px(px_width);

    if (!ensureSpriteSize(middle_sprite, px_width, px_height_font)) {
        return;
    }
    int px_full_string = CalculateFontWidth_px(p_font, text.c_str());

    // Reset to the right edge of the screen
    if (vec_scroll_cord[0] < (px_full_string * -1)) {
        vec_scroll_cord[0] = middle_sprite.width();
    }
    if (px_full_string > px_width) {
        //scroll text 2 is mean px per frame
        vec_scroll_cord[0] -= SCROLLRATE;
        if (!is_init_cords[0] && text.length()) {
            // Scroll if text is bigger than available space
            vec_scroll_cord[0] = middle_sprite.width();
            is_init_cords[0] = true;
        }
    } else if (px_full_string < vec_scroll_cord[0]) {
        // reset sscrolls cord
        vec_scroll_cord[0] = 0;
        is_init_cords[0] = false;
    }

    // Draw text on the sprite
    middle_sprite.setTextColor(COLOR_TEXT_YELLOW);
    middle_sprite.fillSprite(COLOR_BG);
    middle_sprite.setFreeFont(p_font);
    middle_sprite.drawString(text.c_str(), vec_scroll_cord[0], 0);

    // Push sprite to display
    int x_cord = px_margin;
    int y_cord = (_tft.height() - px_height_font) / 2;
    middle_sprite.pushSprite(x_cord, y_cord);
}

void Screen::clear() {
    _tft.fillScreen(COLOR_BG);
}

void Screen::DrawCountdown(const String& countdown, int idx_row, const GFXfont* pFont) const {
    int max_w = GetMaxCountdownTextWidth_px();
    int x = _tft.width() - max_w - px_margin;
    DrawTextOnSprite(countdown, idx_row, x, 0, pFont, max_w, true, countdown_sprite);
}

void Screen::DrawName(const String& name, int row, const GFXfont* pFont) const {
    DrawTextOnSprite(name, row, px_margin, 0, pFont, GetMaxNameTextWidth_px(), false, name_sprite);
}

void Screen::DrawMiddleText(const std::vector<String>& vec_text_lines, bool is_barrier_free, bool has_folding_ramp, bool is_airport, int idx_row) {

    const GFXfont* p_font = &FreeSansBold12pt7b;
    // Calculate dimensions
    auto& vec_scroll_cord = vec_scrolls_coords[idx_row];
    auto& is_init_cords = vec_init_scrolls_coords[idx_row];
    auto& vec_scroll_state = scroll_states[idx_row];
    auto& vec_scroll_ts = scroll_timestamps[idx_row];
    int px_width_countdown = GetMaxCountdownTextWidth_px();
    int px_width_stopcode = GetMaxNameTextWidth_px();
    int px_height_font = CalculatefontHeight_px(p_font);
    // Minus two margins for name and two margins for countdown
    // 4 is count margin around Coundown and Stop code
    int px_width = _tft.width() - px_width_countdown - px_width_stopcode - px_margin * 4;
    if (px_width <= 0 || px_height_font <= 0) {
        Serial.println(F("Sprite dimensions invalid!"));
        return;
    }

    SetMinTextSprite_px(px_width);

    if (!ensureSpriteSize(middle_sprite, px_width, px_height_font)) {
        return;
    }

    constexpr int px_wheelchair = 23;
    constexpr int px_airplane = 24;
    int cnt_lines_actual = static_cast<int>(vec_text_lines.size());
    for (int i = 0; i < std::min(number_text_lines, cnt_lines_actual); ++i) {
        bool draw_wheelchair = i == 0 && is_barrier_free;
        bool draw_airplane = i == 0 && is_airport;
        uint32_t now = millis();
        int px_height_full = static_cast<double>(_tft.height() / cnt_rows);
        int dy = CalculateLineDistance_px(px_height_full, px_margin_lines, px_height_font, number_text_lines, i);
        int px_full_text = CalculateFontWidth_px(p_font, vec_text_lines[i].c_str());
        int px_full_string = px_full_text;
        if (draw_wheelchair){
            px_full_string += px_wheelchair;
        } else if (draw_airplane){
            px_full_string += px_airplane + 3;
        }

        // Reset to the right edge of the screen
        int px_to_scroll = px_full_string - px_width;
        bool do_scrolling = px_to_scroll > 0;

        switch (vec_scroll_state[i]) {
            case WAIT_BEFORE:
                if (do_scrolling) {
                    if (vec_scroll_ts[i] == 0) {
                        vec_scroll_ts[i] = now;
                        vec_scroll_cord[i] = 0;//sprite.width()
                    }
                    if (now - vec_scroll_ts[i] >= DELAY_SCROLL) {
                        vec_scroll_state[i] = SCROLLING;
                    }
                } else {
                    vec_scroll_cord[i] = 0;
                }
                break;

            case SCROLLING:
                if (do_scrolling) {
                    //scroll text 2 is mean px per frame
                    vec_scroll_cord[i] -= SCROLLRATE;
                    if (i > 0 && !is_init_cords[i] && vec_text_lines[i].length()) {
                        // Scroll if text is bigger than available space
                        vec_scroll_cord[i] = 0;//sprite.width();
                        is_init_cords[i] = true;
                    }
                } else if (px_full_text < vec_scroll_cord[i]) {
                    // reset scrolls cord
                    vec_scroll_cord[i] = 0;
                    is_init_cords[i] = false;
                }
                // Scrolling Finished
                if (vec_scroll_cord[i] <= (px_to_scroll * -1)) {
                    vec_scroll_ts[i] = now;
                    vec_scroll_state[i] = WAIT_AFTER;
                }
                break;

            case WAIT_AFTER:
                if (do_scrolling) {
                    if (now - vec_scroll_ts[i] >= DELAY_SCROLL) {
                        // reset scroll coordinates
                        vec_scroll_cord[i] = 0; //sprite.width()
                        vec_scroll_state[i] = WAIT_BEFORE;
                        vec_scroll_ts[i] = now;
                    }
                } else {
                    vec_scroll_cord[i] = 0;
                }
                break;
        }

        // Draw text on the sprite
        middle_sprite.setTextColor(COLOR_TEXT_YELLOW);
        middle_sprite.fillSprite(COLOR_BG);
        middle_sprite.setFreeFont(p_font);
        middle_sprite.drawString(vec_text_lines[i].c_str(), vec_scroll_cord[i], 0);

        if (draw_wheelchair) {
            middle_sprite.drawBitmap(
                px_full_string - px_wheelchair + vec_scroll_cord[i],
                0,
                !has_folding_ramp ? wheelchair_line_bitmap : wheelchair_bitmap,
                px_wheelchair, 22,
                COLOR_TEXT_YELLOW, COLOR_BG
            );
        } else if (draw_airplane) {
            middle_sprite.drawBitmap(
                px_full_string - px_airplane + vec_scroll_cord[i],
                0,
                airplane_bitmap,
                px_airplane, 20,
                COLOR_TEXT_YELLOW, COLOR_BG
            );
        }

        // Push sprite to display
        int x_cord = px_margin + px_margin + px_width_stopcode;
        int y_cord = dy + ((_tft.height() / cnt_rows) * idx_row);
        middle_sprite.pushSprite(x_cord, y_cord);
    }
}

bool Screen::ensureSpriteSize(TFT_eSprite& sprite, int w, int h) const {
    if (w <= 0 || h <= 0) {
        return false;
    }
    if (!sprite.created() || sprite.width() != w || sprite.height() != h) {
        if (sprite.created()) {
            sprite.deleteSprite();
        }
        return sprite.createSprite(w, h) != nullptr;
    }
    return true;
}

void Screen::DrawTextOnSprite(const String& text, int idx_row, int x, int y, const GFXfont* p_font, int px_max_width, bool right_align, TFT_eSprite& sprite) const {
    const int px_width_sprite = CalculateFontWidth_px(p_font, text);
    const int px_height_font = CalculatefontHeight_px(p_font);
    const int px_height_full = _tft.height() / cnt_rows;
    const int dy = CalculateLineDistance_px(px_height_full, 0, px_height_font, 1, 0);

    if (!ensureSpriteSize(sprite, px_max_width, px_height_font)) {
        return;
    }
    sprite.fillSprite(COLOR_BG);

    // Special symbols that draw manually
    bool drawTopRightSquare = text == String("◱");
    bool drawBottomLeftSquare = text == String("◳");
    int offset_x = right_align ? std::max(0, px_max_width - px_width_sprite) : 0;

    if (drawTopRightSquare || drawBottomLeftSquare) {
        int px_sqaure_size = (px_height_font / 2) - 6;
        if (drawTopRightSquare) {
            sprite.fillRect(offset_x + px_height_font / 2, 0, px_sqaure_size, px_sqaure_size, TFT_YELLOW);
            sprite.fillRect(offset_x, px_height_font / 2, px_sqaure_size, px_sqaure_size, TFT_YELLOW);
        } else if (drawBottomLeftSquare) {
            sprite.fillRect(offset_x, 0, px_sqaure_size, px_sqaure_size, TFT_YELLOW);
            sprite.fillRect(offset_x + px_height_font / 2, px_height_font / 2, px_sqaure_size, px_sqaure_size, TFT_YELLOW);
        }
    } else {
        sprite.setTextColor(COLOR_TEXT_YELLOW);
        sprite.setFreeFont(p_font);
        sprite.drawString(text, offset_x, 0);
    }

    sprite.pushSprite(x, y + dy + (px_height_full * idx_row));
}

void Screen::drawLines() const {
    if (cnt_rows <= 1) {
        return;
    }
    if (!ensureSpriteSize(line_sprite, _tft.width(), px_separate_line_height)) {
        return;
    }

    for (int i = 1; i < cnt_rows; ++i) {
        int px_height_and_sprite = (_tft.height() - (px_separate_line_height * i));
        int y_cord = px_height_and_sprite / cnt_rows * i;
        line_sprite.fillSprite(TFT_BLACK);
        line_sprite.drawFastHLine(0, 0, _tft.width(), TFT_BLACK);
        line_sprite.pushSprite(0, y_cord);
    }
}

void Screen::SetMaxNameTextWidth_px(int px_w) {
    if (px_w != px_max_width_name_text) {
        px_max_width_name_text = px_w;
        this->clear();
    }
}

void Screen::SetMaxCountdownTextWidth_px(int px_w) {
    if (px_w != px_max_width_countdown_text) {
        px_max_width_countdown_text = px_w;
        this->clear();
    }
}

int Screen::GetMaxCountdownTextWidth_px() const {
    return px_max_width_countdown_text;
}

int Screen::GetMaxNameTextWidth_px() const {
    return px_max_width_name_text;
}

int Screen::CalculateLineDistance_px(double bodyLength, double segmentMargin, double segmentLength, int segmentCount, int n) const {
    // Calculate the length occupied by segments
    double segmentsLength = segmentCount * segmentLength;

    // Calculate the length occupied by margins
    double marginsLength = (segmentCount - 1) * segmentMargin;

    // Add the lengths to get the total
    double totalSegmentsLength = segmentsLength + marginsLength;

    // Calculate the distance from the beginning of the body to the first line
    double x_firstLine = (bodyLength - totalSegmentsLength) / 2;

    // Calculate the final position based on the first line and segment spacing
    double finalPosition = x_firstLine + (n * (segmentLength + segmentMargin));

    // Convert the final position to an integer and return it
    return static_cast<int>(finalPosition);
}

int Screen::CalculateFontWidth_px(const GFXfont* p_font, const String& str) const {
    // This symbol not exist in p_font this squares draw manuany
    // In squeres Width == Height
    if (str == String("◱") || str == String("◳")) {
        return CalculatefontHeight_px(p_font);  // height == px_width in square
    }

    calc_sprite.setFreeFont(p_font);
    return calc_sprite.textWidth(str);
}

int Screen::CalculatefontHeight_px(const GFXfont* p_font) const {
    // Check if the height has already been calculated for this p_font
    auto it = font_height_cache.find(p_font);
    if (it != font_height_cache.end()) {
        //   If yes, return the stored value
        return it->second;
    }

    const char* t =
        "abcdefghijklmnopqrstuvwxyz"
        "ABCDEFGHIJKLMNOPQRSTUVWXYZ"
        "0123456789";
    calc_sprite.setFreeFont(p_font);

    uint16_t len = strlen(t);
    uint16_t maxH = 0;

    for (uint16_t i = 0; i < len; i++) {
        uint16_t unicode = t[i];
        uint16_t gNum = unicode - p_font->first;
        if (gNum >= p_font->last) continue;  // Skip undefined characters

        GFXglyph* glyph = &(((GFXglyph*)p_font->glyph))[gNum];
        uint16_t h = glyph->height;

        if (h > maxH) maxH = h;
    }

    int height = maxH ? maxH + 1 : 0;

    // Save the calculated value in the cache
    font_height_cache[p_font] = height;

    return height;
}

void Screen::SetMinTextSprite_px(int px_min) {
    px_min_text_sprite = min(px_min_text_sprite, px_min);
}

void Screen::FullResetScroll() {
    for (size_t i = 0; i < vec_scrolls_coords.size(); ++i) {
        for (size_t j = 0; j < vec_scrolls_coords[i].size(); ++j) {
            vec_scrolls_coords[i][j] = 0;
        }
    }

    for (size_t i = 0; i < vec_init_scrolls_coords.size(); ++i) {
        for (size_t j = 0; j < vec_init_scrolls_coords[i].size(); ++j) {
            vec_init_scrolls_coords[i][j] = false;
        }
    }

    for (size_t i = 0; i < scroll_states.size(); ++i) {
        for (size_t j = 0; j < scroll_states[i].size(); ++j) {
            scroll_states[i][j] = ScrollState::WAIT_BEFORE;
        }
    }

    for (size_t i = 0; i < scroll_timestamps.size(); ++i) {
        for (size_t j = 0; j < scroll_timestamps[i].size(); ++j) {
            scroll_timestamps[i][j] = 0;
        }
    }
}

void Screen::SelectiveResetScroll(const std::vector<bool>& isNeedReset) {
    const size_t coord_limit = std::min(vec_scrolls_coords.size(), isNeedReset.size());
    for (size_t i = 0; i < coord_limit; ++i) {
        if (!isNeedReset[i]) continue;
        for (size_t j = 0; j < vec_scrolls_coords[i].size(); ++j) {
            vec_scrolls_coords[i][j] = 0;
        }
    }

    const size_t init_limit = std::min(vec_init_scrolls_coords.size(), isNeedReset.size());
    for (size_t i = 0; i < init_limit; ++i) {
        if (!isNeedReset[i]) continue;
        for (size_t j = 0; j < vec_init_scrolls_coords[i].size(); ++j) {
            vec_init_scrolls_coords[i][j] = false;
        }
    }

    const size_t state_limit = std::min(scroll_states.size(), isNeedReset.size());
    for (size_t i = 0; i < state_limit; ++i) {
        if (!isNeedReset[i]) continue;
        for (size_t j = 0; j < scroll_states[i].size(); ++j) {
            scroll_states[i][j] = ScrollState::WAIT_BEFORE;
        }
    }

    const size_t ts_limit = std::min(scroll_timestamps.size(), isNeedReset.size());
    for (size_t i = 0; i < ts_limit; ++i) {
        if (!isNeedReset[i]) continue;
        for (size_t j = 0; j < scroll_timestamps[i].size(); ++j) {
            scroll_timestamps[i][j] = 0;
        }
    }
}

#pragma once
/*
 * ============================================================================
 *  SafeLCD1602_Rus.h — Помехозащищённый драйвер LCD 1602/2004 I2C (PCF8574)
 *  с поддержкой русского языка UTF-8, автопоиском адреса и защитой шины I2C
 * ============================================================================
 *  Автор: Kradvat (https://github.com/Kradvat/SafeLCD1602_Rus)
 *  Лицензия: MIT (свободное использование в личных и коммерческих проектах)
 *
 *  Ключевые отличия от стандартных библиотек (LiquidCrystal_I2C + LCD_1602_RUS):
 *    1. НОЛЬ внешних зависимостей — нужен только штатный <Wire.h> из Arduino IDE.
 *    2. Пишите обычный русский текст в UTF-8 прямо в кавычках:
 *         lcd.printLine(0, "ТОК: 6.5 А  ПУСК");
 *    3. Умный менеджер 8 ячеек CGRAM с контролем экрана: библиотека помнит,
 *       какие символы сейчас показаны на обеих строках, и НЕ затирает буквы,
 *       которые в данный момент видны на соседней строке!
 *    4. Автопоиск I2C-адреса переходника PCF8574 (0x20..0x27) и PCF8574A (0x38..0x3F).
 *    5. Промышленная помехозащита для силовых установок (сварка, котлы, ЧПУ):
 *       - аппаратная прокачка зажатой шины I2C (9 тактов SCL + STOP);
 *       - защита от зависания МК по таймауту шины Wire (3 мс);
 *       - бесшовное восстановление регистров HD44780 на ходу без мерцания.
 * ============================================================================
 */

#include <Arduino.h>
#include <Wire.h>
#include <avr/pgmspace.h>

class SafeLCD1602_Rus {
public:
  uint8_t addr  = 0x27;
  uint8_t cols  = 16;
  uint8_t rows  = 2;
  bool    found = false;

  SafeLCD1602_Rus(uint8_t columns = 16, uint8_t lines = 2)
    : cols(columns > 20 ? 20 : columns), rows(lines > 4 ? 4 : lines) {
    clearScreenTrack();
    for (uint8_t i = 0; i < 8; i++) {
      cgramGlyphId[i] = 0xFF;
    }
  }

  // Инициализация с автопоиском I2C-адреса (или явным указанием, например begin(0x27))
  bool begin(uint8_t forcedAddr = 0x00) {
    recoverBus();
    Wire.begin();
    Wire.setClock(100000UL);
#if defined(WIRE_HAS_TIMEOUT)
    Wire.setWireTimeout(3000, true);
#endif

    found = false;
    if (forcedAddr != 0x00) {
      addr  = forcedAddr;
      found = probe(addr);
    } else {
      const uint8_t common[] = {0x27, 0x3F};
      for (uint8_t i = 0; i < 2; i++) {
        if (probe(common[i])) {
          addr  = common[i];
          found = true;
          break;
        }
      }
      if (!found) {
        for (uint8_t a = 0x20; a <= 0x3F; a++) {
          if (a > 0x27 && a < 0x38) continue;
          if (probe(a)) {
            addr  = a;
            found = true;
            break;
          }
        }
      }
    }

    initController();
    clearScreenTrack();
    for (uint8_t i = 0; i < 8; i++) {
      cgramGlyphId[i] = 0xFF;
    }
    return found;
  }

  // Мягкое фоновое самовосстановление для силовых шкафов с сильными помехами:
  // перезаписывает конфигурацию HD44780 и активные русские глифы БЕЗ очистки экрана!
  void refreshHealth() {
    recoverIfStuck();
    command(0x28); // 4-бит, 2 строки, 5x8
    command(0x0C); // Дисплей ВКЛ, курсор ВЫКЛ
    command(0x06); // Сдвиг курсора вправо
    for (uint8_t slot = 0; slot < 8; slot++) {
      if (cgramGlyphId[slot] < GLYPH_COUNT) {
        uploadGlyphToSlot(slot, cgramGlyphId[slot]);
      }
    }
    setCursor(curCol, curRow); // Возвращаем указатель HD44780 из CGRAM обратно в DDRAM
  }

  void setBacklight(bool on) {
    backlightMask = on ? BL_BIT : 0x00;
    expanderWrite(0x00);
  }

  void clear() {
    command(0x01);
    delayMicroseconds(1800);
    clearScreenTrack();
  }

  void setCursor(uint8_t col, uint8_t row) {
    static const uint8_t rowOffsets[4] = {0x00, 0x40, 0x14, 0x54};
    if (row >= rows) row = rows - 1;
    if (col >= cols) col = cols - 1;
    curCol = col;
    curRow = row;
    command(0x80 | (col + rowOffsets[row]));
  }

  // Печать полной строки без мерцания (лишнее обрезается, хвост добивается пробелами)
  void printLine(uint8_t row, const char* utf8Text) {
    if (row >= rows) return;

    // Сначала помечаем старое содержимое этой строки как освобождаемое,
    // чтобы её слоты CGRAM могли переиспользоваться для новых букв этой же строки,
    // но слоты ДРУГИХ видимых строк оставались неприкосновенными!
    for (uint8_t c = 0; c < cols; c++) {
      screenSlotUsed[row][c] = 0xFF;
    }

    uint8_t outBytes[20];
    uint8_t outSlots[20];
    uint8_t col = 0;
    const uint8_t* p = (const uint8_t*)utf8Text;

    while (*p != '\0' && col < cols) {
      uint16_t cp = nextUtf8Codepoint(p);
      uint8_t slotUsed = 0xFF;
      outBytes[col] = resolveCodepoint(cp, row, outSlots, col, slotUsed);
      outSlots[col] = slotUsed;
      col++;
    }
    while (col < cols) {
      outBytes[col] = ' ';
      outSlots[col] = 0xFF;
      col++;
    }

    setCursor(0, row);
    for (uint8_t c = 0; c < cols; c++) {
      screenSlotUsed[row][c] = outSlots[c];
      sendByte(outBytes[c], true);
    }
  }

  // Печать произвольного UTF-8 фрагмента с текущей позиции курсора
  void printRus(const char* utf8Text) {
    const uint8_t* p = (const uint8_t*)utf8Text;
    while (*p != '\0' && curCol < cols) {
      uint16_t cp = nextUtf8Codepoint(p);
      screenSlotUsed[curRow][curCol] = 0xFF;
      uint8_t slotUsed = 0xFF;
      uint8_t lcdByte  = resolveCodepoint(cp, curRow, nullptr, 0, slotUsed);
      screenSlotUsed[curRow][curCol] = slotUsed;
      setCursor(curCol, curRow); // Возврат в DDRAM, если загружался новый глиф CGRAM
      sendByte(lcdByte, true);
      curCol++;
    }
  }

  // Аппаратная разблокировка шины I2C (9 импульсов SCL + условие STOP)
  void recoverBus() {
    TWCR = 0;
    pinMode(SDA, INPUT_PULLUP);
    pinMode(SCL, INPUT_PULLUP);
    delayMicroseconds(10);
    for (uint8_t i = 0; i < 9; i++) {
      if (digitalRead(SDA) == HIGH) break;
      pinMode(SCL, OUTPUT);
      digitalWrite(SCL, LOW);
      delayMicroseconds(10);
      pinMode(SCL, INPUT_PULLUP);
      delayMicroseconds(10);
    }
    pinMode(SDA, OUTPUT);
    digitalWrite(SDA, LOW);
    delayMicroseconds(10);
    pinMode(SCL, INPUT_PULLUP);
    delayMicroseconds(10);
    pinMode(SDA, INPUT_PULLUP);
    delayMicroseconds(10);
  }

private:
  static const uint8_t BL_BIT    = 0x08;
  static const uint8_t EN_BIT    = 0x04;
  static const uint8_t RS_BIT    = 0x01;
  static const uint8_t GLYPH_COUNT = 21;

  uint8_t backlightMask = BL_BIT;
  uint8_t curCol = 0;
  uint8_t curRow = 0;
  uint8_t cgramGlyphId[8];          // Какой глиф (0..20) сейчас загружен в слот 0..7
  uint8_t screenSlotUsed[4][20];    // Какой слот CGRAM (0..7 или 0xFF) занят каждой клеткой экрана
  uint8_t nextVictimSlot = 0;

  void clearScreenTrack() {
    for (uint8_t r = 0; r < 4; r++) {
      for (uint8_t c = 0; c < 20; c++) {
        screenSlotUsed[r][c] = 0xFF;
      }
    }
  }

  void recoverIfStuck() {
    pinMode(SDA, INPUT_PULLUP);
    if (digitalRead(SDA) == LOW) {
      recoverBus();
      Wire.begin();
      Wire.setClock(100000UL);
#if defined(WIRE_HAS_TIMEOUT)
      Wire.setWireTimeout(3000, true);
#endif
    }
  }

  bool probe(uint8_t a) {
    Wire.beginTransmission(a);
    return (Wire.endTransmission() == 0);
  }

  void expanderWrite(uint8_t data) {
    Wire.beginTransmission(addr);
    Wire.write(data | backlightMask);
    Wire.endTransmission();
  }

  void write4bits(uint8_t nib) {
    expanderWrite(nib);
    expanderWrite(nib | EN_BIT);
    delayMicroseconds(2);
    expanderWrite(nib & ~EN_BIT);
    delayMicroseconds(45);
  }

  void sendByte(uint8_t val, bool isData) {
    uint8_t rs = isData ? RS_BIT : 0;
    write4bits((val & 0xF0) | rs);
    write4bits(((val << 4) & 0xF0) | rs);
  }

  void command(uint8_t cmd) {
    sendByte(cmd, false);
  }

  void initController() {
    delay(40);
    expanderWrite(0x00);
    delay(10);
    write4bits(0x30); delayMicroseconds(4500);
    write4bits(0x30); delayMicroseconds(4500);
    write4bits(0x30); delayMicroseconds(150);
    write4bits(0x20); delayMicroseconds(150);
    command(0x28);
    command(0x0C);
    command(0x06);
    clear();
  }

  // Декодер UTF-8 (поддерживает ASCII, всю кириллицу А..Я/а..я/Ё/ё и знак градуса °)
  static uint16_t nextUtf8Codepoint(const uint8_t*& p) {
    uint8_t b0 = *p++;
    if (b0 < 0x80) return b0;
    if ((b0 & 0xE0) == 0xC0 && *p != '\0') {
      uint8_t b1 = *p++;
      return ((uint16_t)(b0 & 0x1F) << 6) | (uint16_t)(b1 & 0x3F);
    }
    if ((b0 & 0xF0) == 0xE0 && p[0] != '\0' && p[1] != '\0') {
      uint8_t b1 = *p++;
      uint8_t b2 = *p++;
      return ((uint16_t)(b0 & 0x0F) << 12) | ((uint16_t)(b1 & 0x3F) << 6) | (uint16_t)(b2 & 0x3F);
    }
    return '?';
  }

  // Битовые маски 5x8 всех 20 уникальных заглавных русских букв + знака градуса ° (в PROGMEM = 0 байт RAM!)
  // Индексы глифов:
  //  0:Б  1:Г  2:Д  3:Ж  4:И  5:Й  6:Л  7:П  8:У  9:Ф
  // 10:Ц 11:Ч 12:Ш 13:Щ 14:Ъ 15:Ы 16:Ь 17:Э 18:Ю 19:Я 20:°
  void uploadGlyphToSlot(uint8_t slot, uint8_t glyphId) {
    static const uint8_t GLYPHS[GLYPH_COUNT][8] PROGMEM = {
      {0x1F,0x10,0x10,0x1E,0x11,0x11,0x1E,0x00}, //  0: Б
      {0x1F,0x10,0x10,0x10,0x10,0x10,0x10,0x00}, //  1: Г
      {0x06,0x0A,0x0A,0x0A,0x0A,0x1F,0x11,0x00}, //  2: Д
      {0x15,0x15,0x0E,0x04,0x0E,0x15,0x15,0x00}, //  3: Ж
      {0x11,0x11,0x13,0x15,0x19,0x11,0x11,0x00}, //  4: И
      {0x0A,0x04,0x11,0x13,0x15,0x19,0x11,0x00}, //  5: Й
      {0x07,0x09,0x09,0x09,0x09,0x09,0x11,0x00}, //  6: Л
      {0x1F,0x11,0x11,0x11,0x11,0x11,0x11,0x00}, //  7: П
      {0x11,0x11,0x11,0x0F,0x01,0x11,0x0E,0x00}, //  8: У
      {0x0E,0x15,0x15,0x15,0x0E,0x04,0x04,0x00}, //  9: Ф
      {0x12,0x12,0x12,0x12,0x12,0x1F,0x01,0x00}, // 10: Ц
      {0x11,0x11,0x11,0x0F,0x01,0x01,0x01,0x00}, // 11: Ч
      {0x15,0x15,0x15,0x15,0x15,0x15,0x1F,0x00}, // 12: Ш
      {0x15,0x15,0x15,0x15,0x15,0x1F,0x01,0x00}, // 13: Щ
      {0x18,0x08,0x08,0x0E,0x09,0x09,0x0E,0x00}, // 14: Ъ
      {0x11,0x11,0x11,0x1D,0x13,0x13,0x1D,0x00}, // 15: Ы
      {0x10,0x10,0x10,0x1E,0x11,0x11,0x1E,0x00}, // 16: Ь
      {0x0E,0x11,0x01,0x07,0x01,0x11,0x0E,0x00}, // 17: Э
      {0x12,0x15,0x15,0x1D,0x15,0x15,0x12,0x00}, // 18: Ю
      {0x0F,0x11,0x11,0x0F,0x05,0x09,0x11,0x00}, // 19: Я
      {0x06,0x09,0x09,0x06,0x00,0x00,0x00,0x00}  // 20: °
    };
    command(0x40 | ((slot & 0x07) << 3));
    for (uint8_t i = 0; i < 8; i++) {
      sendByte(pgm_read_byte(&GLYPHS[glyphId][i]), true);
    }
    cgramGlyphId[slot] = glyphId;
  }

  bool isSlotBusyOnScreen(uint8_t slot, const uint8_t* pendingSlots, uint8_t pendingCount) const {
    for (uint8_t r = 0; r < rows; r++) {
      for (uint8_t c = 0; c < cols; c++) {
        if (screenSlotUsed[r][c] == slot) return true;
      }
    }
    if (pendingSlots != nullptr) {
      for (uint8_t i = 0; i < pendingCount; i++) {
        if (pendingSlots[i] == slot) return true;
      }
    }
    return false;
  }

  uint8_t allocateGlyphSlot(uint8_t glyphId, const uint8_t* pendingSlots, uint8_t pendingCount) {
    // 1. Если эта буква уже загружена в CGRAM — используем готовый слот мгновенно!
    for (uint8_t s = 0; s < 8; s++) {
      if (cgramGlyphId[s] == glyphId) return s;
    }
    // 2. Ищем полностью пустой слот
    for (uint8_t s = 0; s < 8; s++) {
      if (cgramGlyphId[s] == 0xFF) {
        uploadGlyphToSlot(s, glyphId);
        return s;
      }
    }
    // 3. Ищем слот, буква которого сейчас НЕ отображается ни на одной строке экрана!
    for (uint8_t k = 0; k < 8; k++) {
      uint8_t s = (nextVictimSlot + k) & 0x07;
      if (!isSlotBusyOnScreen(s, pendingSlots, pendingCount)) {
        nextVictimSlot = (s + 1) & 0x07;
        uploadGlyphToSlot(s, glyphId);
        return s;
      }
    }
    // 4. Если на экране одновременно больше 8 уникальных русских глифов — аккуратная замена
    uint8_t s = nextVictimSlot & 0x07;
    nextVictimSlot = (s + 1) & 0x07;
    uploadGlyphToSlot(s, glyphId);
    return s;
  }

  uint8_t resolveCodepoint(uint16_t cp, uint8_t /*row*/,
                           const uint8_t* pendingSlots, uint8_t pendingCount,
                           uint8_t& outSlot) {
    outSlot = 0xFF;
    if (cp < 0x80) return (uint8_t)cp;
    if (cp == 0x00B0) { // Знак градуса °
      uint8_t s = allocateGlyphSlot(20, pendingSlots, pendingCount);
      outSlot = s;
      return s;
    }
    if (cp == 0x0401 || cp == 0x0451) return 'E'; // Ё / ё -> E

    // Приводим строчные русские буквы а..я (0x0430..0x044F) к заглавным А..Я (0x0410..0x042F):
    // на матрице 5x8 заглавный технический шрифт читается в разы чётче мелких прописных!
    if (cp >= 0x0430 && cp <= 0x044F) {
      cp -= 0x20;
    }

    if (cp >= 0x0410 && cp <= 0x042F) {
      // Таблица для 32 букв А..Я:
      // если старший бит = 0 -> готовый ASCII-символ из ПЗУ дисплея;
      // если старший бит = 0x80 -> индекс уникального глифа 0..19 в PROGMEM.
      static const uint8_t RUS_MAP[32] PROGMEM = {
        'A',        // А
        0x80 | 0,   // Б
        'B',        // В
        0x80 | 1,   // Г
        0x80 | 2,   // Д
        'E',        // Е
        0x80 | 3,   // Ж
        '3',        // З
        0x80 | 4,   // И
        0x80 | 5,   // Й
        'K',        // К
        0x80 | 6,   // Л
        'M',        // М
        'H',        // Н
        'O',        // О
        0x80 | 7,   // П
        'P',        // Р
        'C',        // С
        'T',        // Т
        0x80 | 8,   // У
        0x80 | 9,   // Ф
        'X',        // Х
        0x80 | 10,  // Ц
        0x80 | 11,  // Ч
        0x80 | 12,  // Ш
        0x80 | 13,  // Щ
        0x80 | 14,  // Ъ
        0x80 | 15,  // Ы
        0x80 | 16,  // Ь
        0x80 | 17,  // Э
        0x80 | 18,  // Ю
        0x80 | 19   // Я
      };
      uint8_t code = pgm_read_byte(&RUS_MAP[cp - 0x0410]);
      if ((code & 0x80) == 0) {
        return code;
      }
      uint8_t s = allocateGlyphSlot(code & 0x7F, pendingSlots, pendingCount);
      outSlot = s;
      return s;
    }

    return '?';
  }
};

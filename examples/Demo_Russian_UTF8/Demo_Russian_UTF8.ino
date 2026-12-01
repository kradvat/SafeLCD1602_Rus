/*
 * Пример 1: Вывод русского текста UTF-8 на обычный китайский LCD 1602 I2C
 * Никаких сторонних библиотек (LiquidCrystal_I2C и т.п.) устанавливать НЕ нужно!
 * Адрес переходника (0x27, 0x3F и др.) определяется автоматически.
 */

#include <SafeLCD1602_Rus.h>

SafeLCD1602_Rus lcd(16, 2);

void setup() {
  lcd.begin(); // Автопоиск адреса I2C и инициализация дисплея

  lcd.printLine(0, "ПРИВЕТ, МАСТЕР!");
  lcd.printLine(1, "АДРЕС I2C: 0x27");

  char buf[20];
  snprintf(buf, sizeof(buf), "АДРЕС I2C: 0x%02X", lcd.addr);
  lcd.printLine(1, buf);
  delay(2500);
}

void loop() {
  lcd.printLine(0, "ТОК: 8.5 А  ВКЛ");
  lcd.printLine(1, "ТЕМП: +42° НОРМА");
  delay(2500);

  lcd.printLine(0, "ДАВЛЕНИЕ В НОРМЕ");
  lcd.printLine(1, "УРОВЕНЬ ВОДЫ ОК");
  delay(2500);
}

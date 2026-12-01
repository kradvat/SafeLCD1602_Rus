/*
 * Пример 2: Промышленный режим самовосстановления экрана при силовых помехах
 * (для сварочных аппаратов, электролизёров, котлов, частотников и пускателей).
 */

#include <SafeLCD1602_Rus.h>

SafeLCD1602_Rus lcd(16, 2);
uint32_t lastUiMs     = 0;
uint32_t lastHealthMs = 0;
uint16_t secCounter   = 0;

void setup() {
  lcd.begin();
  lcd.printLine(0, "СИЛОВОЙ КОНТРОЛЬ");
  lcd.printLine(1, "ЗАЩИТА I2C: ВКЛ");
  delay(1500);
}

void loop() {
  uint32_t now = millis();

  // Обновление показаний без мерцания (printLine не требует lcd.clear()!)
  if (now - lastUiMs >= 250UL) {
    lastUiMs = now;
    secCounter = (uint16_t)(now / 1000UL);

    char line1[24];
    snprintf(line1, sizeof(line1), "РАБОТА: %5u С", secCounter);
    lcd.printLine(0, "СТАТУС: НАГРЕВ");
    lcd.printLine(1, line1);
  }

  // Раз в 5 секунд тихо обновляем регистры HD44780 и таблицу CGRAM без мигания:
  // даже если искра пускателя сбила экран, он сам восстановится на лету!
  if (now - lastHealthMs >= 5000UL) {
    lastHealthMs = now;
    lcd.refreshHealth();
  }
}

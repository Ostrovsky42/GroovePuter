# SEQTRAK MELODY · программная проверка 0.9.41–0.9.44

База v0.9.38, ветка agent/20261212-seqtrak-melody. Реализация находится в отдельном рабочем дереве. Версия продукта не изменена. Для запуска использовать корень этого дерева.

![Roll, List, черновик Gate и предпросмотр импорта в SDL](preview.png)

## Как проверить

```sh
bash tests/run_seqtrak.sh
./build/seqtrak-sdl/sdl_main
```

Первый вызов запускает офлайн-тесты и собирает отдельный SDL-стенд. Нужны C++17, Make, Python 3, SDL2 с offscreen-рендерером, SDL2_gfx, pkg-config. Тестовые проекты находятся во временных каталогах. Самостоятельное приложение сохраняет импорт в текущем локальном проекте. Для экспериментов использовать копию.

Выбрать профиль SEQTRAK, остановить воспроизведение. На SYNTH A/B перейти по Alt+Tab в MIDI, открыть список контроллеров через Enter и выбрать последний пункт SEQTRAK MELODY. В стенде пометка SIM означает синтетические данные. [Все клавиши](../../../keys_sheet.md).

Обычная сборка для Cardputer, без прошивки устройства

```sh
bash scripts/build.sh --jobs 4
```

Обычная сборка включает меню, чтение, редактирование и локальный импорт. Обмен предусматривает чтение S1, S2 и DX через USB device, кабель 0, профиль SeqtrakNative и включённый USB OUT. Для исследования H1–H2 используются предполагаемые форма ответа и плотная индексация. До калибровки начала сетки на дисплее доступны данные List в исходных тиках. Клавиши 1, 2 и 3 выбирают SYNTH 1, SYNTH 2 и DX. На реальном инструменте пользователь подтвердил отображение нот SYNTH 1. Точное соответствие времени, чтение S2 и DX ещё требуют проверки. Запись 0x73 включена в обычную сборку после подтверждения пользователем. В SDL симулируется инструмент.

## Результаты по пакетам

| Пакет | Реализация | Свидетельство |
|---|---|---|
| 41A | codec.h, белый список адресов чтения, сборщик 32 байта | test_seqtrak_codec.cpp, vectors.py. Отдельный перебор 128³ адресов дал 407 допустимых. Пакетизатор не принял их с префиксом Change |
| 41B | session.h, reader.h, два буфера, поколение, повторная проверка контекста и затишье после timeout | test_seqtrak_session.cpp и test_seqtrak_reader.cpp. Session 2136 байт, Reader 2416 байт на Linux |
| 41C | read_link.h, cardputer_usb_midi_transport.cpp. Отправляет по одному фрагменту через диспетчер, обрабатывает realtime раньше SysEx, сохраняет адреса восьми последних кадров и счётчики | test_seqtrak_read_link.cpp воспроизводит отказ на каждом фрагменте, отмену и тайм-аут. Время на устройстве ещё не измерено |
| 41D | phrase_notes_view.h, seqtrak_editor.h, seqtrak_editor.inc, общие сетка, сортировка и выделение с локальным редактором | test_seqtrak_ui.cpp открывает меню, рисует оба вида при 240×135 во всех трёх темах. Для контрольной локальной мелодии оба BMP совпали побайтно с рендером страницы из v0.9.38 |
| 42A–C | edit.h и simulator.h, отдельная память синтетического устройства. Проверка исходного снимка, события перед отправкой и всего результата | test_seqtrak_edit.cpp проверяет пропажу пакета, конфликт, повтор и неизвестный результат. test_seqtrak_ui.cpp меняет среднюю ноту аккорда через подтверждение |
| 43A–C | Три независимые партии и три поля. Права в EditCapabilities проверяются до создания черновика | test_seqtrak_matrix.cpp сравнивает всё содержимое трёх партий после каждой из девяти комбинаций. Проверены 127 совпадающих начал, ранняя нота, 13 шагов и границы курсора |
| 44A–C | seqtrak_import.h, проверка точности, свободного назначения и версии источника, сохранение через MelodyPromotion и PatternPagingService | test_seqtrak_import.cpp проверяет повреждение, отказ записи, конфликт, Undo, загрузку страницы и мелодии. test_seqtrak_ui.cpp проверяет отмену и импорт из редактора, 50 открытий и закрытий |

## Сборки и регрессии

Обе сборки выполнены через scripts/build.sh с отключённой PSRAM, m5stack:esp32 3.2.2. Изменение считается от тега v0.9.38.

| Измерение, байт | База | Диагностика с UI | Разница |
|---|---:|---:|---:|
| Код и данные прошивки во Flash | 1 762 674 | 1 771 546 | +8 872 |
| Глобальные данные | 187 764 | 190 316 | +2 552 |
| Остаток динамической памяти по отчёту компоновщика | 139 916 | 137 364 | −2 552 |

В ранее собранном диагностическом ELF через xtensa-esp32s3-elf-nm проверены Reader (2380 байт) и Editor (160 байт). В той сборке символы EditSimulator, SimulatedDevice и SeqtrakImport отсутствовали; текущая обычная сборка включает импорт. Целевой прирост до 4096 байт выдержан.

Отдельно пройдены test_phrase_chord_focus.cpp, test_seqtrak_master_source_regressions.py, run_c9_midi_repair_tests.sh, run_long_melody_range_edit.sh, run_melody_slot_navigation_tests.sh, run_melody_promotion_tests.sh, run_melody_store_tests.sh и run_project_usb_role_ui_tests.sh. ASan/UBSan включены в тестах протокола и автомата, LeakSanitizer отключён. SDL и тесты файлового хранения используют обычную сборку.

## Что важно для интеграции

- В SDL события обрабатывает один вызов handleEvents в mainLoopTick. Синхронный commit не отдаёт управление другим командам. Аудиоколбэк обрабатывает звук и рекордер. Перед публикацией проверяются STOP, отсутствие загрузки страницы, MaterialReference, занятость и токены слотов, проект и поколение страницы. Операции SD проходят вне AudioGuard. На Cardputer предпросмотр и сохранение выполняются в основном цикле после выхода из AudioMutationScope; MIDI follow отключён, воспроизведение и загрузка страниц остановлены. Аргумент exclusiveControlWriter фиксирует владение и не является блокировкой.
- В импорте нет округления. Неподдерживаемые длины и события блокируют сохранение. Note-off velocity отсутствует в локальном формате. Нет экспорта, автоматического изменения паттерна на Yamaha или загрузки проекта целиком.
- [H1–H6](ACCEPTANCE.md) остаются открытыми. Нет замеров USB на инструменте, подтверждённых projectToken и origin, проверки питания и восстановления после отключения, данных о задержке Note Off и запасе стека. Данные сборки показывают статическую память. Перед выпуском повторить проверки на принятой базе 0.9.40.

## Аппаратный тест пользователя

Пользователь подтвердил отображение правильных нот SYNTH 1 на реальном SEQTRAK. В следующую диагностическую сборку добавлены выбор S2/DX, длина паттерна в тактах и шагах, длительность выбранной ноты как доля 1920 тиков на такт и чтение номера проекта 01 10 15 до и после выборки. Адрес подтверждён исследователем сообщества, но ещё не проверен на этой связке. Совпадение номера не обнаруживает перезагрузку того же проекта. Проверки записи остаются открытыми.

## Real-device note edits

The standard Cardputer build includes the USB write path. It edits one field in one existing event and re-reads the entire pattern before and after. Before sending 0x73 it reads the event, mode, selected pattern, project number and STOP status. After any partial transmission failure the result is UNKNOWN and the USB connection must be re-established. No automatic write retry is made. See keys_sheet.md.

The first write on this hardware has not yet been performed. Display reads were confirmed by the user for SYNTH 1. Project number cannot detect reloading the same project. The edit confirmation asks that both transports remain stopped and the selected project and pattern remain unchanged until VERIFIED. Backup and use a disposable project for the initial hardware trial. RAW time is shown with origin 0 because the synth grid origin has not been independently measured.

Build the image with

```sh
bash scripts/build.sh --jobs 4
```

## Review fixes

RX corruption during a partially transmitted change retains the USB write lock until disconnect. Cancellation before the dispatcher consumes APPLY publishes a terminal cancelled result. UNKNOWN overrides transport status on the hardware editor, and the screen asks the user to inspect SEQTRAK and reconnect. A fresh explicit read clears UNKNOWN only when the same project, part and pattern are read successfully.

The regression tests include the original malformed RX and pending-cancel cases, a hardware-path UI rendering test, six write-fragment interruption cases, a fake USB end-to-end write and the original transaction tests. This is test evidence for the software implementation. The physical SEQTRAK write remains unverified.

## Five review iterations

Astra 6.3 completed five sequential reviews. Fixes cover a bounded preflight window, project/part/pattern matching when resolving UNKNOWN, note and values on the confirmation screen, conflicting notifications during read and verification, incomplete incoming SysEx and nested F0 during editing. The normal read parser retains its existing recovery behaviour. Regression tests include test_seqtrak_notifications.cpp, test_seqtrak_partial_notifications.cpp and test_seqtrak_nested_notifications.cpp. Physical SEQTRAK write and USB fault injection remain untested.

## 0.9.45–0.9.46 · Cardputer

[Community wire format](https://github.com/jaeggerr/seqtrak-docs/blob/main/docs/04-sequencer-editing.md#add-an-event--ah--72) defines 0x72 for insert, 0x73 for moving an indexed note and 0x74 for indexed deletion. Duplication uses one insert. New notes probe the end marker. Duplicates probe the source event. The complete preflight comparison remains order-sensitive. After structural edits the verifier checks the complete event multiset, including multiplicity and release velocity. A different ordering alone is acceptable.

AUTO? is a phase estimate for display. Confirm a grid note with K for import. Manual phase resets on changes of USB generation, project, part or pattern. See [controls](../../../keys_sheet.md). Firmware and simulated USB checks do not establish hardware acceptance or power-cycle persistence.


## 0.9.47 · доступ из прошивки

[План, проверки и сценарий на приборе](FIRMWARE.md). На Cardputer Alt+T из SYNTH A/B открывает общий Roll/List, а из DRUMS → GRID открывает просмотр выбранной дорожки. Вход через MIDI сохранён. Протокол чтения барабанов проверяется отдельным имитатором USB в том же наборе тестов.

## 0.9.48 · ручное обновление

[План, изменения в управлении и проверки](RECOVERY-048.md). Автоматическое перечитывание по уведомлению или ошибке отключено. Явный R запрашивает свежие данные. Обычная вставка больше не открывает отдельный экран подтверждения.

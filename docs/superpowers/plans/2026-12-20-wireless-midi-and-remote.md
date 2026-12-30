# GroovePuter Wireless MIDI & Remote — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Цель** — дать музыканту беспроводные ноты, затем синхронизацию, проверяемый доступ к SEQTRAK и отдельный пульт с телефона.

**Архитектура** — один диспетчер MIDI, отдельные адаптеры транспорта и выбор единственного источника Clock. Пульт передаёт команды владельцу состояния. Музыкальный движок не зависит от радиостека.

**Стек** — C++17, SDL2, Arduino M5Stack 3.2.2, ESP32-S3, Bluedroid, ESP-IDF HTTP Server. [Спецификация и аппаратная матрица](../specs/2026-12-20-wireless-midi-and-remote.md) · [Проверки текущей ветки](../reports/2026-12-20-058-preflight.md).

Статус — отложено до решения после 0.9.58. Номера ниже рабочие. Минимальный кандидат следующего цикла ограничить задачами 1–3. Браузер можно поднять в приоритете независимо от поддержки SysEx. Команды тестов и имена новых файлов ниже относятся к будущим изменениям.

## Global Constraints

- Стартовать от принятой ревизии интеграции. Зафиксировать SHA, SDK, настройки и контрольные измерения USB. Каждую задачу завершать отдельным коммитом после проверок.
- FS1B, TILT=1, без PSRAM, статическая DRAM ≤ 191 488 Б, flash ≤ 3 145 728 Б. Радио OFF при загрузке. Один режим и один партнёр. Сохранить формат проектов, NVS и `midiOutDest`.
- Без выделений памяти, сети, логов и ожиданий на пути аудио. Callback только ставит данные в ограниченную очередь. Смена маршрута при STOP и завершённых операциях.
- Сначала тесты на имитаторах. Физическая проверка записи только на копии по отдельному разрешению. Ноль автоповторов записи. У каждого транспорта свой допуск.

## Review Focus

1. Две клавиатуры держат C4. Отключение BLE сохраняет локальную ноту.
2. Старое сообщение после переподключения не должно затронуть нового партнёра.
3. USB и BLE одновременно шлют F8. Темп не удваивается, Start на Yamaha блокирует её редактирование.
4. При обрыве после последнего фрагмента SysEx редактор требует сверку, не повторяет операцию.
5. Запоздалое нажатие Mute со страницы прошлого проекта не меняет новый микс.

---

### 1 · 0.9.59 · Кодек, владение и очередь

- [ ] Создать `tests/run_wireless.sh` с выбором группы `$1`, компиляцией `tests/test_wireless_$1.cpp` через `g++ -std=c++17 -I. -Wall -Wextra -Werror -fsanitize=address,undefined -no-pie` во временный каталог и запуском бинарника. Первая группа — `tests/test_wireless_codec.cpp`.
- [ ] Задать примеры `80 80 90 3C 64` → NoteOn CH1 C4 100, `80 81 90 3C 00` → NoteOff. Проверить усечённый пакет, MTU 23, 8191 → 0 мс, running status, F8 между байтами и равные метки. Запустить `bash tests/run_wireless.sh codec`, подтвердить отсутствие реализации.
- [ ] Реализовать в `src/midi/wireless/ble_midi_codec.h` функции `bool decode(const uint8_t* data, size_t len, EventSink& sink)` и `size_t encode(const Event& event, uint8_t* dst, size_t capacity)`. Хранить состояние в экземпляре соединения. При ошибке не выдавать неполное событие.
- [ ] В `tests/test_wireless_route.cpp` написать случаи 1–2, NoteOff при полной очереди и повтор CC по одному адресу. Сначала получить отказ `bash tests/run_wireless.sh route`.
- [ ] В `src/midi/midi_input_event.h` дописать Ble и Rtp, проверить все применения `rg 'InputSource::' src`. В `src/midi/wireless/route.h` добавить `bool accept(InputSource source, uint32_t generation) const` и сброс только голосов старого поколения. Сохранить резерв 16 событий в `src/midi/midi_input_queue.h`.
- [ ] Повторить обе группы и `bash scripts/ci/run_midi_targets.sh`. При нуле ошибок оформить коммит `Add BLE MIDI codec and source isolation`.

### 2 · 0.9.59 · Одна живая связь

- [ ] Создать `tests/test_wireless_link.cpp` с имитатором GATT. Проверить отмену поиска, отказ выделения памяти, неподписанный Notify, отсутствие Write Without Response, переполнение и повторное соединение через 1/2/4 с. Запустить `bash tests/run_wireless.sh link` до реализации.
- [ ] Реализовать `src/midi/wireless/link.h` с `void tick(uint32_t nowMs)` и `void disconnect()`. Адаптер `src/platform/cardputer_ble_midi.cpp` реализует `IMidiTransport` из `src/midi/midi_transport.h`. Увеличивать `controllerStateEpoch()` при смене приёмника. На READY из старой очереди не играть.
- [ ] Подключить адаптер к `src/platform/cardputer_usb_midi_transport.cpp`. В `src/ui/pages/project_page.cpp` добавить OFF, CONNECT, ADVERTISE, PEER, ROUTE и STATUS. Видимость 30 с. Не запускать радио до выбора. На неудаче показать причину и сохранить проводной маршрут.
- [ ] Повторить группу link, `bash tests/run_ui_navigation_tests.sh` и сборку из раздела 7 для OFF и BLE. Проверить 1000 пар нот, 20 обрывов и 50 циклов памяти по спецификации. Зафиксировать результаты и коммит `Route live MIDI over one BLE connection`.

### 3 · 0.9.60 · Владелец Clock

- [ ] В `tests/test_wireless_clock.cpp` воспроизвести случай 3, 28 800 F8 от каждого из двух портов, FA/FB/FC, потерю связи и возврат без автозапуска. До исправления `bash tests/run_wireless.sh clock` должен выявить отсутствие фильтра.
- [ ] В `src/platform/cardputer_usb_midi_transport.cpp` передавать источник в `pushExternalRealtime`. В `src/midi/wireless/route.h` реализовать `bool ownsClock(InputSource source) const` до увеличения счётчика. Состояние PLAY на Yamaha отслеживать независимо. Использовать `src/midi/transport_clock_runtime.h` и `src/midi/external_midi_clock_tracker.h` без второго генератора.
- [ ] Повторить clock и `bash tests/run_host_tests.sh`. На приёмнике проверить оба направления по 10 мин при 60/120/180 BPM и 30 мин под нагрузкой. При потерях или p95 ошибки интервала > 3 мс оставить NOTES ONLY. Коммит `Select one external clock before counting pulses`.

### 4 · 0.9.61 · SEQTRAK по BLE

- [ ] В `tests/test_wireless_sysex.cpp` задать разрезы F0…F7 на каждой границе MTU, превышение 32 байт, смену поколения и случай 4. `bash tests/run_wireless.sh sysex` должен показать отсутствие сборщика.
- [ ] В `src/midi/wireless/sysex.h` реализовать `bool feed(uint8_t byte, uint32_t generation)`. Адаптировать `src/midi/external_device_sysex_hook.h` и `src/midi/seqtrak/reader.h` к нормализованному кадру. Сохранить 750 мс, паузу 2 мс и один запрос в полёте. Не менять байты Yamaha в `src/midi/seqtrak/codec.h`.
- [ ] В `src/ui/seqtrak_studio.h` показывать LIVE, READ или EDIT по проверенной возможности. Повторить sysex и `bash tests/run_seqtrak.sh`. Зафиксировать отдельно сравнение USB и BLE для каждой партии в `docs/research/seqtrak/ACCEPTANCE.md`. При отсутствии B1–B6 сохранить запрет EDIT. Коммит `Gate wireless SEQTRAK operations by verified capability`.

### 5 · 0.9.62 · Пульт по Wi-Fi

- [ ] В `tests/test_wireless_remote.cpp` задать случай 5, неверные Origin и Host, повтор id с изменённым телом, потерю подтверждения, второго клиента, истечение сессии и внешний Clock. Проверить отказ `bash tests/run_wireless.sh remote`.
- [ ] Создать `src/midi/wireless/remote_protocol.h` с `Result apply(const Command& cmd, uint32_t revision)`. Проверять права и rev у владельца при исполнении. Применять только явные transport.set, tempo.set и mute.set. Запретить tempo.set также при внешней синхронизации.
- [ ] В `src/platform/cardputer_web_remote.cpp` реализовать локальную AP, подтверждение с клавиатуры и HTTP/WS по спецификации. В `web/remote/index.html` сначала показать состояние, затем разрешённые кнопки. Упаковать статику во flash. Отбрасывать устаревшие кадры отображения.
- [ ] Повторить remote, проверить 20 входов, 30 мин USB PLAY и подтверждение p95 ≤ 150 мс. Коммит `Add paired local transport and mute remote`.

### 6 · 0.9.63 · RTP-MIDI отдельно от пульта

- [ ] Добавить `tests/test_wireless_rtp.cpp` для отказа приглашения, другого SSRC, потери, дубля и перестановки пакетов, переполнения sequence и BY. Зафиксировать отказ `bash tests/run_wireless.sh rtp`.
- [ ] В `src/midi/wireless/rtp_session.h` реализовать `void tick(uint32_t nowMs)` и `void close()`, в `src/platform/cardputer_rtp_midi.cpp` связать контрольный и музыкальный порты с одним подтверждённым партнёром. Использовать правила задач 1 и 3.
- [ ] Повторить rtp, route и clock. Записать ОС, драйвер, DAW и фактические результаты задержки, завершения нот и Clock. Коммит `Support one approved network MIDI peer`.

### 7 · Проверка каждого кандидата

- [ ] Сравнить исходный вариант и кандидат на одном SDK с одинаковыми параметрами. Использовать разные каталоги BUILD_PATH для каждой ревизии.

```sh
FQBN='m5stack:esp32:m5stack_cardputer:PSRAM=disabled,PartitionScheme=huge_app,USBMode=default,CDCOnBoot=default,UploadMode=cdc' \
GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS='-DGROOVEPUTER_TILT=1' \
BUILD_PATH="$PWD/build/wireless-$(git rev-parse --short HEAD)" \
bash scripts/build_cardputer_dynbuffers.sh --jobs 3 --warnings all
```

- [ ] Выполнить `bash scripts/ci/run_core.sh`, `bash scripts/ci/run_midi_targets.sh` и `bash tests/run_seqtrak.sh`. Сопоставить с исходной проводной сборкой. Внести замеры в отчёт релизной ветки, обновить `keys_sheet.md` и `src/ui/global_help_content.h` только для доступных функций.
- [ ] Зафиксировать в итоговом коммите результаты и ограничения. Успех host/SDL не открывает аппаратные допуски и не означает публикацию релиза.

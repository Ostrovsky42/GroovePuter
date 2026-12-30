# Перенос недостающих частей Performance Layer в integration/seqtrak-take

Дата: 2026-12-20. Статус: план, код не менялся. Исполнитель этапов: Codex (Haiku-размер этапов), ревью: `reviewer`, тесты: `hw-tester`, документация: `docs-keeper`.

## Цель

Перенести из `experimental/performance-layer` только то, чего в `integration/seqtrak-take` действительно нет и что совместимо с текущим устройством PERFORM, не потратив больше ~1 KB статической DRAM и не добавив работы в аудио-callback.

## Не входит в объём

- Слой CTRL ветки (FILTER/RESONANCE/LEVEL/DRIVE/REVERB/DELAY/DENSITY в движке), жесты `Alt+G/R/F/C`, морф сцен внутри аудио-движка. Причина ниже (раздел 1, «Конфликты»).
- Фикс `875560ee` (резервирование кадра дисплея до I2S): в цели уже сделан иначе. Допускается только тест-сторож (этап E1, по желанию).
- `MidiLatestPitchBendStore` как отдельный файл: механизм в цели уже есть (`LatestControlSlot` в `ExternalNoteQueue`), его расширяем.
- Восстановление USB Host transfer recovery из merge-коммита `a83066b4`: построчно не сверялось, в этот план не входит.
- MIDI Learn, профили контроллеров, aftertouch/MPE (отложены ещё в PLAN.md ветки).
- Изменение незакоммиченного снижения DRAM в дереве цели (`src/dsp/*wavetable*`, `mini_drumvoices.*`, `sp12_drum_rom_tables.h`, скрипты памяти и т. д.).

## Исходные данные (проверено по коду)

- Цель: `build/seqtrak-take-integration-058`, ветка `integration/seqtrak-take`, HEAD `ce48e432`, в рабочем дереве незакоммиченное снижение DRAM (по словам вызывающего: ~159972 из 191488 B, запас ~31.5 KB).
- Источник: `experimental/performance-layer` в основном репозитории, коммиты `563ca2fb`, `734a2aff`, `875560ee`, `a83066b4` (merge), `d05fd1fb` (docs).
- Большая часть `563ca2fb` уже перенесена по ханкам планом `docs/superpowers/plans/2026-10-13-smart-play-restoration.md` (SP-2, SP-6, коммит `5fbccbe6`), с явным запретом: «No performance FX, scenes, new internal live synth target». Отчёт: `docs/superpowers/reports/2026-10-13-smart-play-progress.md`.

Две поправки к постановке задачи:
1. `src/input/performance_config_save_timer.h` в цели **есть** (с другим API: `changed/due/saved/retryAfter`), и сохранение PERFORM-конфига уже работает (`keyboard_v2` + миграция с `keyboard_v1`, `src/platform/cardputer_performance_config_store.cpp`).
2. В ветке сцены хранились в **NVS** (`gp_perf/scenes_v1`, 84 B), а не на SD. «Сцены на SD» — это новая разработка, а не перенос.

---

## 1. Сверка ветки с целью по функциям

### 1.1 Что уже есть (переносить не нужно)

| Функция ветки | Где в цели | Примечание |
|---|---|---|
| Идентичность входа source/generation/channel/cable/key | `src/midi/midi_input_event.h` (`InputKey.cable`), `src/input/performance_intent.h` | SP-2 |
| Sustain по источнику/каналу/кабелю | `src/midi/midi_input_dispatcher.h`, `setSustain`, `kMaxSustainOwners = 32` | SP-2 |
| Разделение CC120 / CC123 | `src/midi/midi_input_parser.h` (`AllSoundOff`/`AllNotesOff`), `GroovePuter.ino` ~1349 → `releaseExternalChannel` | SP-2 |
| Отбрасываемые потоки без recovery | `src/midi/midi_input_queue.h` `isDroppable`; коалесценция CC в `ExternalNoteQueue::LatestControlSlot` (16 слотов) | SP-2 |
| Вывод pitch bend на USB/UART с повтором последнего значения | `src/midi/usb_midi_output.cpp` ~1422, `pendingPitchBends_[16]`, `servicePitchBendRetries()`; `sendPitchBend` в USB и UART транспортах | **Ни одного производителя `MusicalEventType::PitchBend` в цели нет** — путь мёртвый |
| ARP/LATCH через CC80/CC81 | `src/input/performance_control.h`, `GroovePuter.ino` ~1334, `MANUAL.md:558`, тесты `test_c9_midi_input_dispatcher.cpp`, `test_smart_play_config.cpp` | Железо: строки M3/M4 чек-листа `2026-10-13-smart-play-hardware-checklist.md` — `NOT_RUN` |
| Сохранение PERFORM-конфига через перезагрузку | `cardputer_performance_config_store.cpp`, вызовы `GroovePuter.ino:716` (init) и `:1303` (service) | Работает, но **пишет NVS и во время воспроизведения** (см. 1.3) |
| Кадр дисплея до I2S DMA (`875560ee`) | `GroovePuter.ino:594–627`: `setRotation`+`begin` (RGB565 с откатом на RGB332, экран `BOOT: DISPLAY MEMORY LOW`) идут раньше `g_audioOut.begin` | Заменено более полным решением. Теста-сторожа порядка в цели нет |
| Общий владелец chord quality (изменения `chord_progression.h`, `tonal_materializer.cpp`) | HGS SP-1 | Заменено |

### 1.2 Чего нет

| Функция ветки | Состояние в цели |
|---|---|
| MUSICAL pitch bend на входе (14 бит, режим `PitchBendMode`, NUDGE как совместимость) | Парсер отбрасывает LSB (`midi_input_parser.h:96`), `InputKind::PitchBend` — только NUDGE-кнопки (`midi_input_dispatcher.h:557`), настройки входа `kSettingsVersion = 1` без режима |
| Агрегация bend в `PerformanceKeyboard` (в ветке 48 владельцев) | Нет |
| Коалесценция bend при переполнении `MidiControlEventQueue` | Нет. **В цели переполнение этой очереди событием PitchBend считается критическим и ставит All Notes Off на цель** (`midi_control_event_queue.h`, ветка `droppedCritical_` → `markPendingAllNotesOff`). Сейчас это скрыто, потому что bend никто не шлёт |
| Фильтр USB-кабеля входа + настройки v3 | Кабель переносится в идентичности, но не фильтруется и не сохраняется |
| `performance_scene.h`, `cardputer_performance_scene_store.*`, вкладки CTRL/SCENE | Нет |
| Слой CTRL в движке и жесты | Нет (сознательно исключён 2026-10-13) |

### 1.3 Конфликты с текущим устройством цели

1. **CTRL ветки против MACRO/TILT цели.** В цели живые параметры принадлежат другим владельцам: вкладка MACRO (`TENSION/ENERGY/SPACE/MUTATION` + `CC LINK`, `src/performance/performance_macro_cc.h`, упакованный атомик `performanceMacroStatePacked_`), слой TILT (`src/midi/effect_layers.h`, `src/input/tilt_axis.h`) и 11 контроллеров SEQTRAK (`src/midi/cutoff_sweep.h`: CUTOFF, REVERB, DELAY, RESO, VOLUME, ...). CTRL ветки управлял внутренними фильтром и посылами через ~40 атомиков в `MiniAcid` и применением на границе аудио-блока. Перенос дал бы второго владельца для CUTOFF/REVERB/DELAY и новую работу в аудио-callback.
2. **Сцены ветки опираются на CTRL.** Снимок = 7 значений CTRL + маска мьютов + маска эффектов, применение и морф — внутри аудио-движка по тикам. Без CTRL сцены в исходном виде переносить некуда; нужен новый состав сцены (решение пользователя, раздел 7).
3. **Вкладки PERFORM.** В цели 7 контекстов (`KEY CHORD ARP RHYTHM INPUT LOOP MACRO`), `static_assert(Count <= 8)` из-за 3-битного поля continuity. Место есть ровно для **одной** новой вкладки (SCENE). CTRL и IN из ветки не поместятся и не нужны.
4. **`734a2aff`** касается только клавиш жестов CTRL → неприменим.
5. **Клавиши PERFORM.** Буквы — ноты (`QWERTYUIOP`, `ASDFGHJKL`), `Z/C/V/B/M/Del/X/'` заняты LOOPER/TILT/паникой. Клавиши сцен должны жить внутри вкладки tools или на модификаторах; решение пользователя.
6. **NUDGE против MUSICAL.** Владелец пользуется nanoKEY2: кнопки pitch двигают курсор/скорость ARP (NUDGE). В ветке новый конфиг по умолчанию MUSICAL. Для цели умолчание должно остаться NUDGE, иначе пропадёт привычная функция кнопок.
7. **SEQTRAK как вход и выход одновременно** (MIDI IN follow). Если SEQTRAK шлёт bend и стоит MUSICAL + выход на тот же канал — возможна петля/эхо. Проверка на железе.

---

## 2. Рекомендация: что переносить и в каком порядке

| Приоритет | Кусок | Почему | Объём |
|---|---|---|---|
| 1 | **A. Безопасное по аудио сохранение PERFORM-конфига** | Конфиг уже сохраняется, но NVS-запись может прийтись на PLAY. Это дефект в реальном продукте, а не новая функция | 3 этапа, ≤ 16 B DRAM |
| 2 | **B. MUSICAL pitch bend** (вход 14 бит → PERFORM → MIDI OUT/SEQTRAK) | Единственная реально отсутствующая MIDI-функция ветки; выходная половина уже лежит мёртвым кодом | 6 этапов, ~100–130 B DRAM |
| 3 | **C. CC80/81** | Код уже есть; осталось принять на железе | 0 этапов кода |
| 4 | **D. Сцены PERFORM на SD** | Только после решения пользователя о составе сцены. Переносить сцены ветки как есть не рекомендую (конфликт 1.3/1–2) | 5 этапов, ≤ 512 B DRAM |
| — | E. Тест-сторож порядка «дисплей до I2S» | Дешёвая защита уже сделанного фикса | 1 этап, только тест |
| не делать | CTRL-слой, жесты, `734a2aff`, `875560ee` как код, `MidiLatestPitchBendStore` как файл, фильтр кабеля | Заменено или конфликтует; кабель — только если у пользователя есть многопортовый контроллер | — |

---

## 3. Общие правила для всех этапов

- **Точка старта.** Реализация начинается только после того, как снижение DRAM закоммичено (или в отдельном worktree от коммита, который его содержит). Иначе замеры DRAM смешаются с чужим незакоммиченным изменением. См. решение 1 в разделе 7.
- Стейджить только явные пути. Никогда `git add -A`: хост-тесты пишут `projects/`, `patterns/` и прочее в cwd. Коммит и push — только по просьбе пользователя. Не переходить на `main`, не делать rebase.
- Аудио-callback (`audioTask` в `GroovePuter.ino:170`): никаких аллокаций, NVS, SD, мьютексов, `AudioMutationScope` в новом коде.
- SDL: правка только заголовка даёт «Nothing to be done» и старый бинарник — после правки `.h` трогать `.cpp` (`touch`), прежде чем пересобирать `platform_sdl`.
- Изменение управления → в том же наборе изменений: `MANUAL.md`, `src/ui/docs/keys.md`, `src/ui/global_help_content.h` (`kPerformLines`, строка ~412). `keys_sheet.md` в цели описывает только SEQTRAK MELODY; его трогать, только если новая клавиша относится к SEQTRAK Studio.

### Пересечение с параллельным планом

`docs/superpowers/plans/2026-12-20-tilt-internal-shake-gate.md` (то же дерево, тот же HEAD) меняет группу TILT в PERFORM > INPUT (`PerformInputRow`, `static_assert` в `perform_page.h:46–51`, `cycleTiltSetting`) и вводит TILT для встроенного звука. Этап B6 добавляет строку в тот же enum, а состав сцен D зависит от того, кто станет владельцем внутреннего CUTOFF после TILT-плана. Порядок слияния B6/D4 и TILT-этапов согласует пользователь; не вести оба одновременно в одном дереве.

### 3.1 Как мерить DRAM (для каждого куска)

1. Базовая сборка на коммите старта (релизные флаги, как в `.github/workflows/release.yml`):
   ```
   FQBN='m5stack:esp32:m5stack_cardputer:PSRAM=disabled,PartitionScheme=huge_app,USBMode=default,CDCOnBoot=default,UploadMode=cdc' \
   GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS='-DGROOVEPUTER_TILT=1' \
   bash scripts/build_cardputer_dynbuffers.sh --warnings all
   bash scripts/check_cardputer_dram_budget.sh build/cardputer-adv-dynbuffers/GroovePuter.ino.elf
   ```
   Записать total, `.dram0.data`, `.dram0.bss`, flash.
2. После каждого куска — та же пара команд, дельта к базе.
3. Атрибуция: `xtensa-esp32s3-elf-nm -S --size-sort -C build/cardputer-adv-dynbuffers/GroovePuter.ino.elf | grep -E 'g_performanceKeyboard|g_externalNotes|g_controlQueue|g_inputQueue|g_inputDispatcher|PerformPage|scene'` до и после.
4. Размеры изменённых структур закреплять `static_assert(sizeof(...) == N)` в заголовке, чтобы рост ловился и на хосте, и на Xtensa. Хост (64 бит) и Xtensa (32 бит) различаются, поэтому ассерт ставить только на структуры без указателей.
5. Потолок: если кусок превышает свою оценку больше чем вдвое — стоп, вопрос пользователю.

### 3.2 Базовые прогоны тестов (каждый этап)

- `bash tests/run_smart_play_tests.sh` (не входит в `run_host_tests.sh`, запускать отдельно)
- `bash tests/run_host_tests.sh`
- `bash tests/run_performance_closure_tests.sh`
- для MIDI: `bash tests/run_0_9_11_c4_midi_convergence_tests.sh`, `bash tests/run_c9_midi_repair_tests.sh`, `bash tests/run_midi_performance_route_binding_0_9_7_tests.sh`
- для UI PERFORM: `python3 tests/test_performance_instrument_ui_source_regressions.py`, `bash tests/run_midi_perform_ui_polish_tests.sh`, `bash tests/run_perform_page_arrows_tests.sh`
- `make -C platform_sdl -j4`
- сборка Cardputer по 3.1

---

## 4. Кусок A — сохранение PERFORM-конфига без записи NVS во время звука

### Суть проблемы

`serviceCardputerPerformanceConfig` (`cardputer_performance_config_store.cpp`) пишет `Preferences::putBytes` через 700 мс тишины после изменения, не глядя на транспорт. Запись во внутренний flash отключает кэш на обоих ядрах, и `AudioTask` (ядро 1, код во flash) стоит всё это время. Буфер вывода: `dma_desc_num = 4` × `dma_frame_num = 256` при 22050 Гц ≈ 46 мс, блок 512 кадров ≈ 23 мс. Обычная короткая запись NVS в этот запас укладывается, а стирание сектора 4 KB при сборке мусора NVS (десятки мс, в худшем случае больше) — нет. Изменение ARP/LATCH через CC80/81 во время игры — основной сценарий, поэтому запись почти всегда придётся на PLAY.

То же самое уже делает запись настроек MIDI IN (`cardputer_midi_settings_session.cpp:256`, `putUInt` на каждое изменение). Это вне объёма куска A, вопрос пользователю — решение 3.

### Политика (рекомендуемая)

Сохранять, только когда одновременно:
- прошло ≥ 700 мс с последнего изменения (как сейчас);
- звук «тихий»: транспорт остановлен (`g_miniAcid->isPlaying() == false`), у `PerformanceKeyboard` нет удерживаемых/залоченных нот (`heldCount() == 0 && externalHeldCount() == 0`, ARP не звучит), LOOPER не в Play/Overdub, PARTNER-респондер неактивен, MIDI Player не играет, транспорт не во власти внешнего клока.

Следствие для пользователя: если выключить питание, не остановив воспроизведение, последние изменения PERFORM не сохранятся. Это пишется в `MANUAL.md`.

Миграция v1 → v2 при загрузке (`loadCardputerPerformanceConfig` делает `save`) идёт в `setup()` после `startAudioTask()`, но транспорт тогда остановлен, звука нет. Оставить, отметить в комментарии.

### DRAM

+4…12 B (флаг «ждём тишины» и, возможно, отметка времени начала тишины в `PerformanceConfigSaveTimer`/store). Flash < 1 KB.

### Realtime

Код выполняется только в `loop()`; предикат «тихо» — чтение уже существующих флагов/атомиков. В аудио-callback ничего не добавляется. Диагностический замер (A1) добавляет в callback одно чтение `micros()` и сравнение — **только под флагом сборки**, в релизе отсутствует.

### Этапы

**A1. Замер: правда ли NVS-запись рвёт звук (диагностическая сборка).**
- Файлы: `GroovePuter.ino` (под `#ifdef GROOVEPUTER_NVS_STALL_PROBE`), при необходимости `src/dsp/miniacid_engine.h` (`perfStats`).
- Сначала проверить, есть ли в `perfStats` максимум интервала между блоками; если нет — под флагом добавить `maxBlockGapUs` (одна запись `uint32_t` из аудио-задачи, чтение из loop).
- Проба: при PLAY по клавише-диагностике (или раз в 2 с, 50 раз) вызывать `saveCardputerPerformanceConfig` с чередующимися значениями; печатать в `[PERF]` дельту `audioUnderruns` и `maxBlockGapUs`.
- Приёмка: сборка с флагом и без флага зелёная; без флага бинарник по DRAM совпадает с базой ±0 B. Сам замер делает пользователь на железе (см. чек-лист A, строка HA0). Код пробы в продукт не коммитится без решения пользователя.

**A2. Чистый предикат и таймер (хост).**
- Файлы: `src/input/performance_config_save_timer.h` — добавить `bool due(uint32_t nowMs, bool audioQuiet) const` (старый `due(nowMs)` оставить или убрать вместе со всеми вызовами); новый тест-кейс в `tests/test_smart_play_config.cpp` (регистрация уже есть в `tests/run_smart_play_tests.sh:55`).
- Тесты (red → green):
  1. Изменение во время PLAY, PLAY длится 10 минут виртуального времени → `due` всё время false.
  2. Изменение, затем STOP через 100 мс → `due` true не раньше 700 мс от изменения.
  3. Изменение при STOP, но удерживаются ноты → false; отпускание → true.
  4. Ошибка записи → `retryAfter` ждёт новое окно тишины, без зацикливания записи на каждом проходе.
  5. Новое изменение во время ожидания перезапускает окно 700 мс.
- Приёмка: `bash tests/run_smart_play_tests.sh smart_play_config` зелёный; новые тесты красные на старом коде.

**A3. Подключение в store и sketch.**
- Файлы: `src/platform/cardputer_performance_config_store.h/.cpp` (параметр `bool audioQuiet` в `serviceCardputerPerformanceConfig`, хост-заглушка тоже), `GroovePuter.ino:1303` (вычислить `audioQuiet` из перечисленных флагов; если какого-то флага нет в API — **не изобретать**, а вернуть вопрос в отчёте).
- Source-regression: в `tests/test_performance_instrument_ui_source_regressions.py` (или соседнем Python-тесте Smart Play) проверить, что `serviceCardputerPerformanceConfig(` вызывается в sketch ровно один раз и с аргументом тишины.
- Документы: `MANUAL.md:560` — «KEY, CHORD, ARP and RHYTHM configuration is saved once playback is stopped and no notes are held, then restored at startup.» `keys.md`, `global_help_content.h`, `keys_sheet.md` — без изменений (клавиш нет).
- Приёмка: базовые прогоны 3.2, сборка Cardputer, DRAM-дельта ≤ 16 B.

### Чек-лист на железе (A)

| ID | Действие | Ожидание |
|---|---|---|
| HA0 | Диаг-сборка A1. PLAY, 50 принудительных записей | Записать `underruns`, `maxBlockGapUs`. Это данные для решения, а не приёмка |
| HA1 | Релизная сборка. PLAY, изменить ARP RATE, ждать 5 с, смотреть `[PERF]` | `underruns` не растёт, записи нет (лог store) |
| HA2 | Изменить ARP RATE в PLAY, STOP, отпустить ноты, ждать 2 с, перезагрузить | Значение сохранилось |
| HA3 | Изменить в PLAY и выключить питание без STOP | Значение не сохранилось (ожидаемо, описано в MANUAL) |
| HA4 | CC80=127 с контроллера в PLAY, STOP, перезагрузка | ARP ON после загрузки |
| HA5 | Строка S7 старого чек-листа Smart Play | Настройки переживают перезагрузку; LATCH не остаётся ON при ARP OFF |

---

## 5. Кусок B — MUSICAL pitch bend

### Устройство (под цель, не копия ветки)

```
USB/UART RX → MidiInputParser (14 бит) → MidiInputQueue (64, SPSC)
  → MidiInputDispatcher [задача dispatch, cardputer_usb_midi_transport.cpp:713]
      MUSICAL + PERFORM  → ExternalNoteQueue (коалесценция LatestControlSlot)
                            → loop → PerformanceKeyboard::externalPitchBend (агрегация владельцев)
                            → router → QueuedUsbMidiSink → MidiControlEventQueue (коалесценция bend)
                            → задача dispatch → UsbMidiOutput (уже есть) → USB/UART
      MUSICAL + SYN A/B  → router (MidiInput source) → тот же выход; InternalSynthOutput игнорирует
      NUDGE              → как сейчас (кнопки pitch)
```

Владение очередями:
- `MidiInputQueue`: производитель — разбор пакетов в задаче dispatch, потребитель — та же задача (`service`). Центр (MSB 64) уже неотбрасываемый (`isDroppable`).
- `ExternalNoteQueue`: единственный производитель — задача dispatch; потребитель — `loop()`. Слот коалесценции пишет только производитель, `consumedSequence` — только потребитель. Этот SPSC-инвариант надо сохранить; если UART-вход когда-нибудь получит свою задачу, нужна отдельная очередь.
- `MidiControlEventQueue`: производитель — `loop()`, потребитель — задача dispatch. Bend при переполнении **не должен** ставить All Notes Off.
- Аудио-задача не участвует: `InternalSynthOutput` уже пропускает `PitchBend` («no channel pitch-bend surface»).

Сброс в центр (8192) обязателен при: отпускании последнего владельца, отключении/смене поколения источника, CC120 по каналу, `PerformanceKeyboard::panic()` (вызывается при смене выхода, `perform_page.cpp:353`), переключении MUSICAL→NUDGE, смене `SEND TO` / цели клавиатуры.

### DRAM (оценка)

| Изменение | Оценка |
|---|---|
| `MidiInputEvent`: байт LSB в существующий паддинг (сейчас 20 B) | 0 B, `static_assert(sizeof == 20)` |
| `ExternalNoteQueue::Event`: флаг `pitchBend` в паддинг, значение 7+7 бит в `note`/`velocity` | 0 B, ассерт текущего размера |
| `LatestControlSlot::value` `uint8_t` → `uint16_t`, псевдоконтроллер 128 = bend | 0 B (ожидается тот же 24 B), ассерт |
| `MidiControlEventQueue`: 4 слота «последний bend по цели» (атомик 32 бит: значение 14 бит + флаг + счётчик) + счётчик потребителя | ~32 B |
| `PerformanceKeyboard`: 4 владельца bend × ~16 B + sequence (не 48, как в ветке) | ~68 B |
| `MidiInputRoutingConfig::pitchBendMode` (+1 B на каждую копию конфига) | ~4–8 B |
| **Итого** | **~100–130 B, потолок 256 B** |

### Этапы

**B1. Парсер и событие: 14 бит.**
- Файлы: `src/midi/midi_input_event.h` (поле `lsb` или `value14` без роста размера; обновить комментарий у `InputKind::PitchBend`), `src/midi/midi_input_parser.h:96`, `tests/test_0_9_11_c4_midi_ingress.cpp` (или соседний тест парсера).
- Тесты: `E0 00 00` → 0; `E0 00 40` → 8192; `E0 7F 7F` → 16383; `velocity` по-прежнему MSB (NUDGE не меняется); `sizeof(MidiInputEvent)` не вырос.
- Приёмка: тесты красные до правки; базовые MIDI-прогоны зелёные.

**B2. Режим в настройках входа, совместимый с откатом.**
- Файлы: `src/midi/midi_input_dispatcher.h` (`enum class PitchBendMode : uint8_t { Nudge = 0, Musical = 1 }`, поле в `MidiInputRoutingConfig`, `isValidConfig`, сравнение `same` в `cardputer_midi_settings_session.cpp:271`), `src/platform/cardputer_midi_settings_session.cpp`.
- Хранение: **отдельный NVS-ключ** `grooveputer/midi_bend` (1 байт), слово `midi_in` v1 не трогать — так прошивка до порта прочитает свои настройки при откате (в ветке v3 ломала откат: старая прошивка отвергает версию ≠ 1 и выключает MIDI IN). Нет ключа → `Nudge`.
- Тесты: `tests/test_c9_midi_input_settings.cpp` — v1-слово без ключа → Nudge; ключ с мусором → Nudge; кодек ключа отдельной чистой функцией.
- Приёмка: старые тесты настроек зелёные без правки ожиданий.

**B3. Диспетчер: MUSICAL.**
- Файлы: `src/midi/midi_input_dispatcher.h` (`case InputKind::PitchBend`, ~557), `MidiExternalNoteSink` — новый виртуальный `externalPitchBend(uint16_t value14, PerformanceInputIdentity)` с пустой реализацией по умолчанию; `tests/test_c9_midi_input_dispatcher.cpp`.
- Поведение: NUDGE — без изменений, байт в байт. MUSICAL + PERFORM → `performSink_->externalPitchBend`. MUSICAL + SYN A/B → `router_->route(MusicalEvent{PitchBend, MidiInput, ...})`. DRUMS → игнор. Отключение источника/смена поколения → сток получает центр для владельца (через существующие пути `releaseSustainForSource/Session`).
- Тесты: NUDGE-последовательность nanoKEY2 (`64→54→0→64`) даёт те же `externalNudge`; MUSICAL даёт `externalPitchBend` с точным значением; старое поколение отвергается; disconnect даёт центр.

**B4. Коалесценция на обоих стыках.**
- Файлы: `src/midi/external_note_queue.h` (bend через `LatestControlSlot`, псевдоконтроллер 128, расширенное значение; `Event` с флагом `pitchBend`), `src/midi/midi_control_event_queue.h` (bend при переполнении → слот «последний по цели», а не `markPendingAllNotesOff`; `tryPop` отдаёт его, когда кольцо пусто), `tests/test_external_note_queue.cpp`, `tests/test_midi_control_event_queue.cpp`.
- Тесты: поток 1000 bend при полной очереди → ни одного recovery/All Notes Off; потребитель видит последнее значение, включая финальный центр; NoteOff-резерв (8) не съедается; bend старого поколения не доходит; ассерты размеров.
- Приёмка: `droppedCritical` не растёт от bend в тестах.

**B5. `PerformanceKeyboard`: агрегация и сброс.**
- Файлы: `src/input/performance_keyboard.h/.cpp` (`externalPitchBend`, `kMaxExternalPitchBendOwners = 4`, «последний изменивший» как в ветке, сброс в `panic()`, `releaseExternalInput`, `releaseExternalChannel`, `setTarget`); `GroovePuter.ino` в цикле разбора `ExternalNoteQueue` (~1322) — новая ветка `note.pitchBend` ставится после уже существующей проверки сессии в начале цикла (`cardputerMidiInputIdentityCurrent`), чтобы bend старого подключения отбрасывался; тест `tests/test_smart_play_input_ownership.cpp` (или ближайший существующий тест владения).
- Тесты: два источника, последний выигрывает; отпускание одного возвращает значение другого; выход пятого владельца при заполненной таблице — отказ без порчи; `panic()` шлёт ровно один центр; повтор того же значения не шлёт событие; событие на роутере имеет `source = PerformanceKeyboard`, цель = текущая цель.
- Проверка проводом: тест через `UsbMidiOutput` с фейковым транспортом (по образцу C4 convergence) — bend уходит на канал `generatedChannel(target)`; при режиме выхода INTERNAL не уходит.

**B6. UI и документы.**
- Решение пользователя (раздел 7, решение 4) — где строка. Рекомендация: PERFORM > INPUT, новая строка `BEND: NUDGE / MUSICAL` сразу после `LEAD STYLE` в группе MIDI IN.
- Файлы: `src/ui/pages/perform_page.h` (`PerformInputRow`, обновить `static_assert` про TILT как последнюю группу и `kInputRowCount`), `perform_page.cpp` (подпись, подсказка, Left/Right, сохранение через `setCardputerMidiInputRoutingConfig`), view continuity (`restoreViewContinuity` уже ограничивает строку по `kMaxRowByContext` — проверить индекс INPUT).
- Документы: `MANUAL.md:537` (список строк MIDI IN + что делает MUSICAL: колесо уходит на MIDI-выход цели PERFORM, внутренние синты его не слышат; NUDGE — кнопки pitch двигают курсор/ARP RATE), `src/ui/docs/keys.md:213` (строки INPUT), `src/ui/global_help_content.h` `kPerformLines` (одна строка `BEND row  NUDGE / MUSICAL wheel`), `keys_sheet.md` — без изменений.
- Тесты: `python3 tests/test_performance_instrument_ui_source_regressions.py`, `bash tests/run_perform_page_arrows_tests.sh`, `bash tests/run_midi_perform_ui_polish_tests.sh`; SDL-скрин вкладки INPUT (вход MIDI в SDL не подключён — проверяется только UI).
- Приёмка: DRAM-дельта куска B ≤ 256 B.

### Чек-лист на железе (B)

| ID | Действие | Ожидание |
|---|---|---|
| HB1 | NUDGE (умолчание), nanoKEY2: кнопки pitch на вкладке MELODY notes и в ARP | Поведение как до порта |
| HB2 | Откат на прошивку до порта и обратно | MIDI IN остаётся включённым, BEND возвращается в NUDGE только если ключа нет |
| HB3 | MUSICAL, SEND TO PERFORM, выход SEQTRAK (MIDI или LAYER), держать ноту, крутить колесо | SEQTRAK гнёт высоту; отпускание колеса возвращает строй |
| HB4 | То же, выход INTERNAL | Внутренний синт не гнётся (ожидаемо), ничего не зависает |
| HB5 | Крутить колесо непрерывно 30 с во время PLAY с Pattern на том же канале SEQTRAK | Ноты Pattern не обрываются (нет All Notes Off), в `[PERF]` нет underrun, после остановки строй в центре |
| HB6 | Держать колесо отклонённым и выдернуть USB | На SEQTRAK строй возвращается в центр |
| HB7 | SEQTRAK одновременно MIDI IN (follow) и выход, MUSICAL | Нет петли/дрожания высоты |
| HB8 | Записать, откликается ли каждая дорожка SEQTRAK (SYNTH1/2, DX) на bend и какой у неё диапазон | Факт в отчёт |

---

## 6. Кусок C — CC80/81

Код и документация уже в цели. Работа — только приёмка на железе, строки M3/M4 из `docs/superpowers/reports/2026-10-13-smart-play-hardware-checklist.md`:

| ID | Действие | Ожидание |
|---|---|---|
| HC1 | CC80: 0, 64, 127, 63, затем 127 дважды | 0–63 OFF, 64–127 ON, повтор ON остаётся ON |
| HC2 | ARP OFF, CC81=127; затем ARP ON и снова CC81=127 | Первый — тост `LATCH NEEDS ARP`; второй включает LATCH |
| HC3 | CC80=127 с SEQTRAK, подключённого как MIDI IN (если он шлёт CC80/81 сам) | Записать, не включает ли SEQTRAK ARP случайно |

DRAM: 0. Документы: без изменений, если HC1–HC3 проходят.

---

## 7. Кусок D — сцены PERFORM на SD (условный)

**Точка остановки: не начинать D1, пока пользователь не ответил на решения 5–8.** Ниже — план для рекомендуемого варианта.

### Рекомендуемый состав сцены (родной для цели)

Сцена = снимок живого состояния, у которого в цели уже есть владелец:
- 4 значения MACRO (`TENSION/ENERGY/SPACE/MUTATION`) + `CC LINK` — через `setPerformanceMacroState` (упакованный атомик, безопасен для аудио; Codex обязан проверить, что сеттер не берёт `AudioMutationScope`);
- базовые значения контроллеров SEQTRAK (`cutoff_sweep.h`, 11 штук, по синту A/B — где именно хранится «held» значение, Codex проверяет и докладывает до кода);
- по решению: маска внутренних мьютов (Synth A/B + дорожки барабанов).

Не входит: TILT (выключается при перезагрузке по дизайну), паттерны, Take, Song, гармония, конфиг клавиатуры.

### Поведение
- 8 слотов `S1–S8`. CAPTURE только явным действием (с подтверждением при перезаписи занятого слота). RECALL в STOP — сразу; в PLAY — на ближайшей границе такта, как её видит `loop()` (опоздание до одного кадра UI; во время автосохранения кадр бывает до ~1.9 с — это ограничение надо принять или отказаться от «на такт»).
- Морф (1/2/4/8 тактов) — не в v1. Если нужен — через существующий механизм свипа `cutoff_sweep.h` (длительности 1…32 тактов), не через аудио-движок.

### Хранение на SD
- Файл `perform_scenes.bin` под корнем данных (`src/storage/data_root.h`, путь — константа там же, как `kTiltSettingsFile`). Глобально или в проекте — решение 6.
- Формат: magic, версия, `validMask`, 8 фиксированных записей, CRC16. Запись атомарно: `.tmp` → проверка → rename (сначала поискать готовый помощник атомарной записи в `src/storage/`; не писать второй).
- Загрузка лениво при первом открытии вкладки SCENE (как TILT: «Nothing touches it at boot»). Запись только в `loop()` по CAPTURE; **не** брать `AudioMutationScope` (запись «Save As в PLAY» уже держала аудио-гард 4.2 с — не повторять). SD не отключает кэш flash, поэтому, в отличие от NVS, сама запись звук не рвёт; страдает только кадр UI.

### Realtime и очереди
- Recall отправляет до 22 CC (11 × 2 синта) — **через существующий бюджет `PassBudget` (`kCcSendsPerPass = 4`)**, а не пачкой: CC при переполнении `MidiControlEventQueue` (31 место) считается критическим и даёт All Notes Off.
- Аудио-задача ничего нового не делает; макросы читаются ею уже сейчас.

### DRAM
Банк в RAM: 8 × (~4 макроса + 1 link + 22 CC + 2 маска ≈ 30 B) + заголовок ≈ 250 B; состояние вкладки ~8 B. Буфер записи — на стеке `loop()` ≤ 300 B (проверить high-water mark стека loop в `[PERF]`). **Потолок 512 B.**

### Этапы

**D0. Разведка без кода.** Codex отвечает в отчёте: где хранятся базовые значения 11 контроллеров по синтам; есть ли в `src/storage/` атомарная запись; потокобезопасность `setPerformanceMacroState`; как `loop()` может узнать границу такта (`ProjectTransportTimeline`/опубликованный тик). Приёмка: отчёт с файлами и строками; без него D1 не начинать.

**D1. Чистая модель и кодек (хост).** `src/performance/performance_scene_bank.h` (новый; имя не `PerformanceScene`, чтобы не путать с проектной `Scene`), `tests/test_performance_scene_bank.cpp`, регистрация в `tests/run_host_tests.sh`. Тесты: круговой кодек, порча CRC, неверная версия, неполный файл, `validMask`, recall пустого слота → отказ без изменений, `static_assert` размера.

**D2. SD-хранилище.** `src/platform/cardputer_performance_scene_file.h/.cpp` (под `ARDUINO`, хост-заглушка), путь в `data_root.h`. Тест на хосте через существующий фейковый FS, если он есть; иначе source-regression: нет `AudioMutationScope`, есть `.tmp`+rename, нет вызова при загрузке.

**D3. Захват/применение.** Адаптер «снимок ⇄ владельцы» (макросы, CC-база, мьюты) в отдельном файле; применение CC через бюджет прохода; recall в PLAY откладывается до границы такта. Тесты на хосте для адаптера с фейковыми владельцами: порядок, бюджет ≤ 4 CC за проход, отмена отложенного recall при STOP.

**D4. Вкладка SCENE.** `PerformanceToolContext::Scene` (Count станет 8 — предел continuity; новых вкладок после этого не будет), строки: слот, действие (CAPTURE/RECALL), статус (`S1*` грязный, `QUEUED: NEXT BAR`). Клавиши — по решению 7. Обновить `restoreViewContinuity` (строки хранятся только для первых 6 контекстов — SCENE строку не восстанавливает, это допустимо, но записать). Тесты UI-регрессий и SDL-скрин.

**D5. Документы.** `MANUAL.md` (новый раздел `### SCENE` после `### MACRO`, строка 562), `src/ui/docs/keys.md` (табличка вкладок, строка 180 и 194: `KEY -> ... -> MACRO -> SCENE`), `global_help_content.h` `kPerformLines`, `keys_sheet.md` — нет (не SEQTRAK Studio).

### Чек-лист на железе (D)

| ID | Действие | Ожидание |
|---|---|---|
| HD1 | Без SD-карты открыть SCENE | Понятный статус `NO SD`, никаких зависаний |
| HD2 | Выставить макросы и CUTOFF, CAPTURE S1; изменить; CAPTURE S2; STOP; RECALL S1/S2 | Значения возвращаются сразу; SEQTRAK получает CC |
| HD3 | PLAY, RECALL S2 | `QUEUED: NEXT BAR`, смена на границе такта; ноты не обрываются |
| HD4 | Перезагрузка, открыть SCENE | S1/S2 на месте |
| HD5 | CAPTURE во время PLAY | Нет underrun в `[PERF]`; заметная пауза UI записать |
| HD6 | Испортить файл (обрезать) на ПК | Сцены пустые, файл не затирается без CAPTURE |

---

## 8. Кусок E (по желанию) — тест-сторож порядка загрузки

**E1.** В `tests/test_cardputer_input_source_regressions.py` (или ближайший source-regression для sketch) проверить, что `g_display.begin()` и `bufferReady()` стоят раньше `g_audioOut.begin(kSampleRate, kBlockFrames)` в `GroovePuter.ino`. Продуктовый код не меняется. DRAM 0. Документы не нужны.

---

## 9. Три самых рискованных места

1. **Bend и `MidiControlEventQueue`.** В цели PitchBend при переполнении этой очереди — «критическое» событие и All Notes Off на цель. Если включить MUSICAL без B4, колесо во время PLAY будет обрывать ноты SEQTRAK. B4 обязан идти до B5/B6.
2. **NVS-запись во время PLAY.** Есть уже сейчас и в PERFORM-конфиге, и в настройках MIDI IN. Масштаб на этом железе не измерен; HA0 даёт данные. Политика «сохранять только в тишине» меняет поведение для пользователя (выключение без STOP теряет изменения).
3. **Сцены без владельца.** Сцены ветки описывают состояние, которого в цели нет. Перенос «как есть» тянет CTRL-слой в аудио-движок и второго владельца CUTOFF/REVERB/DELAY. Отправка 22 CC при recall без бюджета снова упрётся в риск 1.

---

## 10. Решения пользователя (открытые)

1. **База.** Начинать после коммита снижения DRAM в `integration/seqtrak-take` или в отдельном worktree от него? До ответа кода нет.
2. **Политика сохранения PERFORM-конфига.** (а) только в тишине — рекомендую; (б) как сейчас, в PLAY тоже; (в) решить после замера HA0. Сборку-пробу A1 можно сделать до ответа.
3. **Настройки MIDI IN** (`grooveputer/midi_in`) тоже пишут NVS на каждое изменение. Переводить их на ту же отложенную запись в рамках куска A или оставить?
4. **Pitch bend.** Нужен ли вообще? Если да: умолчание NUDGE (рекомендую) или MUSICAL; строка в PERFORM > INPUT (рекомендую) или в PROJECT > MIDI; пересылать ли bend при SEND TO = SYN A/B на MIDI-выход синта.
5. **Сцены: делать ли.** Если да — состав: родной для цели (MACRO + CC LINK + базы контроллеров SEQTRAK, рекомендую) или перенос CTRL-слоя ветки в аудио-движок (не рекомендую).
6. **Сцены: где хранить.** Один файл на устройство или по файлу на проект?
7. **Сцены: клавиши.** Внутри вкладки SCENE: Up/Down слот + Enter RECALL + Ctrl+Enter CAPTURE? Или цифры 1–8 во вкладке? Буквы PERFORM — ноты, их не трогаем.
8. **Сцены: морф и мьюты.** Нужен ли морф в v1 (через свипы `cutoff_sweep.h`) и входят ли внутренние мьюты в сцену?
9. **Фильтр USB-кабеля входа.** Есть ли у вас многопортовый контроллер? Если нет — не переносим.
10. **CC80/81.** Оставляем фиксированные номера (сейчас) или когда-нибудь делаем настраиваемыми (MIDI Learn отложен)?

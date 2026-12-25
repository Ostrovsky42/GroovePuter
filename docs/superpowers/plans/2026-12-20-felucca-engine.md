# Felucca ANALOG (DUAL OSC): довести до штатного движка

Дата: 2026-12-20. Дерево: `build/seqtrak-take-integration-058`, ветка `integration/seqtrak-take`, HEAD `ce48e432`.
Источник эксперимента: ветка `experiment/dsp-b-felucca-analog-r2` основного репозитория (`experiments/felucca_analog/`).

## 0. Главное, что нужно знать до начала

Запрос сформулирован как «добавить новый движок». **В дереве он уже есть и уже в релизах.**

- `src/dsp/felucca_analog_voice.{h,cpp}`, `src/dsp/felucca_analog_c.c`, `src/dsp/felucca/*` (engine + таблицы 22 050 Гц + `LICENSE.felucca`) добавлены коммитами `b4c81269` и `ba5b095f` (ветка `experiment/dsp-b-analog-integrated`).
- В UI движок называется **`DUAL OSC`**. Сцена хранит имя `"DUAL OSC"` (`scenes.cpp: isStableSynthEngineName`).
- Коммит `b4c2d538` (2026-10-26) включил флаг `GROOVEPUTER_FELUCCA_ANALOG` в `scripts/build.sh` и `platform_sdl/Makefile` безусловно. Release CI собирает через `build_cardputer_dynbuffers.sh` → `build.sh`, поэтому DUAL OSC входит в теги **v0.9.20, v0.9.22, v0.9.23, v0.9.24, v0.9.38**. У пользователей уже могут быть сцены с `"DUAL OSC"`.
- Текущий статический DRAM 159 972 Б **уже включает** движок.

Поэтому план описывает **продуктизацию**, а не добавление движка. Нужно закрыть то, что осталось экспериментальным:

| Пробел | Где видно |
|---|---|
| Host-тесты собираются без флага, и DUAL OSC в CI не проверяется | `tests/run_s1_synth_engine_switch_tests.sh` (нет felucca в `SRCS`), `test_new_synth_voices.cpp`; `run_dual_osc_preset_ui_tests.sh` не вызывается из `run_host_tests.sh` |
| Нет тестов стабильности, NaN, уровня и детерминизма для адаптера в дереве | только UI-тест пресетов |
| Совместимость сцен держится на флаге компиляции | `#if defined(GROOVEPUTER_FELUCCA_ANALOG)` в `scenes.cpp`, `swappable_synth_voice.*`, `miniacid_engine.cpp` |
| Атрибуция есть только как `LICENSE.felucca` в исходниках | нет NOTICE в README и в релизном пакете; нет provenance (upstream SHA, FORK.diff, генератор таблиц) |
| `MANUAL.md` перечисляет 6 движков, DUAL OSC нет | `MANUAL.md:270-277` |
| Нет замера CPU внутри прошивки | REPORT.md r2: «CPU в прошивке GroovePuter не измерен» |
| Комментарии называют код «experiment (not the product image)» | `felucca_analog_voice.h:2`, `fa_analog_impl.h:2` |
| Пресеты в дереве (INIT + 12 библиотечных) расходятся с пресетами раунда 2 (INIT, DUAL SAW, DEEP BASS, ACID LEAD) | `dual_osc_presets.h`; `fa_preset(1..3)` в UI недостижимы |

## 1. Цель и объём

**Цель:** DUAL OSC (Felucca ANALOG) — штатный внутренний mono-движок. Его покрывают host-тесты в CI, у него зафиксирована совместимость сцен, есть атрибуция MIT, замер CPU и DRAM внутри прошивки и документация.

**Входит:** этапы 1–9 ниже.

**Не входит (без отдельного решения пользователя):**
- новые параметры и звук: фильтровая огибающая (`fenv` библиотечных пресетов адаптер игнорирует, `mod.cutoff = 0`), accent на фильтр, другая глайд-константа (60 мс), LFO;
- изменение схемы сцены (`kSynthStateSchemaVersion = 1`, `PersistedSynthPatch::kMaxParams = 6`). У DUAL OSC ровно 6 параметров, седьмой без смены схемы не сохранится;
- полифония внутри одного трека. Движок mono; «полифония» в этой прошивке означает одновременные экземпляры: Synth A + Synth B (`NUM_303_VOICES = 2`), плюс короткий кроссфейд при смене движка;
- перенос `GROOVEPUTER_AUDIO_TIMING_PROBE` в это дерево (см. решение D6);
- незакоммиченное DRAM-сокращение в этом дереве (`audio_wavetables.*`, `mini_drumvoices.*`, `sp12_drum_rom_tables.h` и др.). Его не трогать.

**Предусловие для Codex.** Работу начинать только после того, как DRAM-изменение закоммичено (или в отдельном worktree от коммита, который его содержит). Иначе `git add` по явным путям легко захватит чужие файлы, а замеры DRAM будут сравнивать неодинаковые базы.

## 2. Как это устроено сейчас (проверено по коду)

- Интерфейс `IMonoSynthVoice` (`src/dsp/mono_synth_voice.h`): `startNote/release/process()` по одному сэмплу, 6 нормализованных параметров через `Parameter`.
- `FeluccaAnalogVoice` рендерит блок `CTL = 32` сэмпла в `block_[32]` (int32) и отдаёт по сэмплу из `process()`. Состояние движка `fa_inst` (~200 Б) выделяется `calloc` в конструкторе.
- Движок создаётся в `SwappableSynthVoice::createVoice` (`make_unique`) на управляющем потоке. Вызовы идут из `setSynthEngine` (UI под `withAudioGuard`) и из загрузки сцены. Аудиопоток движок не создаёт и не освобождает (S1, 0.9.19).
- Частота прошивки: `kSampleRate = 22050`, `kBlockFrames = 512` (`src/audio/audio_config.h`). Таблицы `fe_tables.h` собраны на `FS 22050`. При другой частоте `enabled_ = false`, и голос молчит, а не играет на неверной высоте.
- Параметры: `0 Preset` (13 опций), `1 Cutoff`, `2 Reso`, `3 Decay` (30–2400 мс) на MAIN; `4 Wave` (7 опций), `5 Drive` на MORE. Preset имеет индекс 0, чтобы при восстановлении он применялся первым, а сохранённые ручки поверх него.
- Пресет хранится нормализованным: `idx / (count − 1)` (`Parameter::normalized`). **Изменение числа пресетов сдвинет пресет у всех сохранённых сцен.**
- Engine, `dsp_impl.h`, `eng_analog_impl.h` и `felucca_engine.h` побайтно совпадают с `fork22k/` из ветки эксперимента (проверено `diff`). `LICENSE.felucca` совпадает с `vendor/felucca/LICENSE`.
- Изменяемых `static` в `src/dsp/felucca/*` нет. Таблицы — `static const`, они лежат в flash rodata, и статический DRAM от движка ≈ 0.

## 3. Этапы

Каждый этап = один коммит (по явной просьбе пользователя), стейджинг только явными путями. После каждого этапа запускается `hw-tester`, затем `reviewer`.

### Этап 1. Базовая линия и provenance (код продукта не меняется)

**Файлы:** `docs/dsp/felucca/BASELINE.md` (новый); `tools/felucca/gen_engine_tables.py`, `tools/felucca/FORK.diff`, `tools/felucca/UPSTREAM_SHA` (копии из `experiments/felucca_analog/fork22k/tools/`, `FORK.diff`, `vendor/felucca/UPSTREAM_SHA`).

**Что сделать:**
1. Перегенерировать таблицы: `python3 tools/felucca/gen_engine_tables.py --fs 22050 <tmp>/fe_tables.h` и проверить `cmp` с `src/dsp/felucca/fe_tables.h`. Если не совпадает, остановиться и доложить.
2. Собрать два release-образа с флагами из `.github/workflows/release.yml` (FQBN с `CDCOnBoot=default`, `-DGROOVEPUTER_TILT=1`):
   ```sh
   FQBN='m5stack:esp32:m5stack_cardputer:PSRAM=disabled,PartitionScheme=huge_app,USBMode=default,CDCOnBoot=default,UploadMode=cdc' \
   BUILD_PATH="$PWD/build/felucca-on"  GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS='-DGROOVEPUTER_TILT=1' \
     bash scripts/build_cardputer_dynbuffers.sh --warnings all
   FQBN=... BUILD_PATH="$PWD/build/felucca-off" GROOVEPUTER_BUILD_EXTRA_CPP_FLAGS='-DGROOVEPUTER_TILT=1 -UGROOVEPUTER_FELUCCA_ANALOG' \
     bash scripts/build_cardputer_dynbuffers.sh --warnings all
   ```
   `-U` стоит после `-D` из `build.sh` и отключает движок. Сначала проверить в логе компиляции, что порядок флагов именно такой.
3. Для обоих ELF: `bash scripts/check_cardputer_dram_budget.sh <elf>`, `xtensa-esp32s3-elf-size -A`, `nm -S --size-sort | grep -Ei 'fa_|felucca|analog|PITCH_OCT|SVF_G|TANH_Q15|FE_POLE'`. Записать разницу `.dram0.data`, `.dram0.bss`, `.flash.text`, `.flash.rodata` и размер `.bin`.
4. Хостом посчитать `sizeof(FeluccaAnalogVoice)` и `fa_inst_bytes()`: это heap на экземпляр.
5. Прогнать существующие тесты: `tests/run_dual_osc_preset_ui_tests.sh`, `tests/run_s1_synth_engine_switch_tests.sh`, `tests/run_seqtrak.sh`. Записать PASS/FAIL как есть, ничего не чинить.

**Приёмка:** в `BASELINE.md` есть таблица DRAM/flash (on/off), heap на экземпляр, результат `cmp` таблиц и статус трёх тестов. Ожидание, которое надо проверить, а не принять на веру: Δ статического DRAM ≤ 64 Б, Δ flash ≈ 8–12 КБ (код + таблицы 3 588 Б).

**Точка остановки:** если Δ DRAM > 256 Б или таблицы не совпали, доложить до этапа 2.

### Этап 2. Golden-фикстуры совместимости до любых правок

**Файлы:** `tests/fixtures/felucca/scene_dual_osc_v1.json`, `tests/fixtures/felucca/scene_six_engines_v1.json`, `tests/fixtures/felucca/render_hashes.txt`, `tests/make_felucca_fixtures.cpp` (генератор, запускается один раз).

**Что сделать:** на **текущем** коде (с `-DGROOVEPUTER_FELUCCA_ANALOG=1`) сохранить через `SceneManager` две сцены:
- A = DUAL OSC, пресет `ACID`, затем Cutoff изменён вручную (проверка, что ручка перекрывает пресет); B = DUAL OSC, `INIT`, Wave = `Sub`, Drive = 40;
- сцена с A = SH101 и B = WAVEMORPH (регрессия шести движков).

Для каждого из 13 пресетов записать SHA-256 первых 22 050 сэмплов `process()` после `startNote(110 Гц, accent=0, slide=0, vel=100)` (float → int16 перед хешем).

**Приёмка:** фикстуры и хеши в репозитории. Генератор детерминирован: два запуска дают одинаковые файлы.

### Этап 3. Host-тест голоса: стабильность, NaN, уровень, детерминизм

**Файлы:** `tests/test_felucca_analog_voice.cpp`, `tests/run_felucca_analog_voice_tests.sh`, `tests/run_host_tests.sh` (одна строка вызова).

Сборка: C-шим `src/dsp/felucca_analog_c.c` компилируется как C (`-std=c11`), остальное как C++17, `-fsanitize=address,undefined -fno-sanitize-recover=all`. Образец — `tests/run_dual_osc_preset_ui_tests.sh` и `run_s1_synth_engine_switch_tests.sh`.

**Проверки (каждая — отдельная функция):**
1. **Стресс:** 5 000 случайных нот (MIDI 0–127, accent/slide/velocity случайны, фиксированный seed), каждый пресет, случайные `setParameterNormalized` между нотами. Все сэмплы `std::isfinite`, ASan/UBSan молчат.
2. **Вход-мусор:** `startNote(NaN)`, `startNote(+inf)`, `startNote(0)`, `startNote(-1)`, `startNote(30000 Гц)`. Не падает, выход конечен. *Сейчас `startNote` проверяет только `freqHz <= 0.0f`, а NaN проходит в `log2f` и в UB-приведение `(int32_t)floorf(NaN)`. Ожидается RED, исправление в `felucca_analog_voice.cpp`: `if (!enabled_ || !(freqHz > 0.0f) || !std::isfinite(freqHz)) return;`.*
3. **Пик:** для всех 13 пресетов на MIDI 24–96 `|x| ≤ 1.5` (раунд 2: пик INIT 1,02 до мастера). Фактический максимум печатать.
4. **Уровень:** RMS удерживаемой ноты 1 с на MIDI 36/48/60/72/84 для INIT, SAW LEAD, SQR BASS, ACID. Сравнить с `Sh101SynthVoice` на тех же нотах. Записать дБ в лог теста; assert только на коридор ±1 дБ от значений, зафиксированных в этом этапе (регрессия, не вердикт по звуку).
5. **Хвост:** после `release()` и 1 с в последних 1 000 сэмплах `|x| < 0.002` (как `test_new_synth_voices.cpp`).
6. **Верх диапазона:** ноты MIDI 123–127 звучат на высоте MIDI 122 (проверка периода по переходам через ноль) и не дают NaN.
7. **Задержка начала ноты:** `startNote` в произвольной фазе блока; первая ненулевая выборка появляется не позже чем через 32 сэмпла. Фиксирует известную квантизацию 1,45 мс.
8. **Частота ≠ 22 050:** `FeluccaAnalogVoice(44100)` даёт только нули.
9. **Детерминизм:** хеши этапа 2 воспроизводятся побайтно.
10. **Engine switch под ASan:** добавить `felucca_analog_voice.cpp` и объект C-шима в `SRCS` `run_s1_synth_engine_switch_tests.sh`, а в `test_s1_synth_engine_switch.cpp` добавить переключения SH101 → DUAL OSC → WAVEMORPH → DUAL OSC во время ноты.

**Приёмка:** `bash tests/run_felucca_analog_voice_tests.sh` exit 0; `run_host_tests.sh` его вызывает; пункт 2 сначала RED, после исправления GREEN.

### Этап 4. Realtime-аудит адаптера (source-регрессии)

**Файлы:** `tests/test_felucca_realtime_source_regressions.py`, вызов в `run_felucca_analog_voice_tests.sh`.

**Проверки:**
- в `src/dsp/felucca/*.h` нет `malloc|calloc|realloc|free|new |delete|printf|Serial|std::string|std::vector|xSemaphore|vTaskDelay`;
- в `felucca_analog_voice.cpp` `calloc` встречается только в конструкторе, `free` только в деструкторе; в телах `process`, `startNote` и `release` нет запрещённых вызовов (парсить тело функции по скобкам, как в существующих `*_source_regressions.py`);
- `inst_ == nullptr` ведёт к `enabled_ = false`. Тест рантайма: подменить `fa_inst_bytes` нельзя, поэтому проверка по исходнику;
- в `tb303_params_page.cpp` применение пресета и смена движка выполняются внутри `withAudioGuard` (уже так, строки 426 и 1144–1148; тест закрепляет это);
- `adjustSynthParameter` и `setSynthParameter` для синтов вызываются из UI под guard. Найти все вызовы; если вызов без guard найдётся, **не чинить молча**, а вынести в отчёт reviewer.

**Не делать на этом этапе:** перенос `expf/powf/log2f` из блока в предрасчёт. Сейчас это ~3 трансцендентные функции на 32 сэмпла; на железе голос стоит 2,3 %. Менять DSP стоит только если этап 7 покажет нехватку CPU, и тогда с перезаписью хешей этапа 2.

**Приёмка:** тест GREEN на текущем коде. Если он RED, это находка, которая решается отдельно, а не правкой теста.

### Этап 5. Убрать экспериментальный флаг (по решению D5)

Вариант по умолчанию: флаг удалить, движок безусловный.

**Файлы:** `src/dsp/swappable_synth_voice.{h,cpp}`, `src/dsp/miniacid_engine.cpp` (`setSynthEngine`, `getAvailableSynthEngines`), `scenes.cpp` (`isStableSynthEngineName`), `src/dsp/felucca_analog_voice.{h,cpp}` (убрать `#if` и слова «experiment / not the product image»), `src/dsp/felucca/fa_analog_impl.h` (комментарий), `scripts/build.sh` (строки 90–92), `platform_sdl/Makefile:2`, `tests/run_seqtrak.sh`, `tests/run_dual_osc_preset_ui_tests.sh`, `docs/acceptance/critical-review/tb303-level-audit/README.md` (команда сборки), `scripts/release.sh` (сейчас собирает без флага; после удаления флага расхождение исчезает само).

**Правила:**
- persisted-идентификатор остаётся `"DUAL OSC"` навсегда. Вынести его в одну константу (`kFeluccaEnginePersistedName` в `felucca_analog_voice.h`) и использовать в трёх местах парсинга;
- `SynthEngineType::FELUCCA_ANALOG = 7` не менять;
- если по D2 меняется отображаемое имя, добавить его как алиас в оба парсера (`SwappableSynthVoice::parseEngineName`, `MiniAcid::setSynthEngine`) **перед** проверками `SID`, `AY`, `FM`, `PSG`, `303`. Это проверки по подстроке, поэтому новое имя не должно их содержать (например, `"ANALOG FM"` превратится в TB303). Сохранять всё равно `"DUAL OSC"`;
- `run_dual_osc_preset_ui_tests.sh` вызвать из `run_host_tests.sh`.

**Тесты:**
- `tests/test_felucca_scene_compat.cpp`, собранный **без** `-D`: фикстуры этапа 2 загружаются, параметры совпадают с сохранёнными (|Δ| ≤ 1e-6), рендер совпадает с хешами;
- сцена шести движков грузится как раньше;
- source-регрессия: `GROOVEPUTER_FELUCCA_ANALOG` не встречается в `src/`, `scenes.cpp`, `scripts/`, `platform_sdl/`, `tests/*.sh` (в `docs/` можно);
- release-сборка из этапа 1 (`felucca-on`) даёт тот же `.dram0.*`, что до этапа (±0 Б).

**Приёмка:** всё выше GREEN; `bash tests/run_host_tests.sh` без новых RED относительно базовой линии этапа 1.

### Этап 6. Лицензия и атрибуция

**Файлы:** `THIRD_PARTY_NOTICES.md` (новый, корень), `src/dsp/felucca/README.md` (новый), `README.md` (раздел License: одна строка-ссылка), `scripts/package_hardware_candidate.py` и шаг упаковки в `.github/workflows/release.yml` (положить `THIRD_PARTY_NOTICES.md` рядом с `.bin`), `tests/test_third_party_notices.py`.

**Содержание:**
- `THIRD_PARTY_NOTICES.md`: «Felucca-Engines, ANALOG engine. Copyright (c) 2026 Leo Kuroshita (@kurogedelic), Hügelton Instruments. MIT» + полный текст лицензии + upstream SHA `04ffe903eb87a752305d1e5b10da01b53e4ab004` + URL upstream (**спросить пользователя, в эксперименте URL не записан**) + список изменений: нижняя граница FS 32000 → 16000 в `dsp.c`, снят int32-кап в генераторе, таблицы перегенерированы на 22 050 Гц, файлы переименованы `.c` → `_impl.h`;
- `src/dsp/felucca/README.md`: provenance, как перегенерировать таблицы (`tools/felucca/`), что адаптер `fa_analog_impl.h` — код GroovePuter, а не upstream;
- SPDX и строка copyright остаются в каждом upstream-файле.

**Тест** `test_third_party_notices.py`: `LICENSE.felucca` побайтно равен тексту в NOTICES; в `dsp_impl.h`, `eng_analog_impl.h` и `felucca_engine.h` есть `SPDX-License-Identifier: MIT` и `Leo Kuroshita`; SHA в NOTICES равен `tools/felucca/UPSTREAM_SHA`.

**Приёмка:** тест GREEN; release-артефакт содержит NOTICES (проверка по `package_hardware_candidate.py --dry-run` или по списку файлов пакета).

### Этап 7. Замер CPU и памяти внутри прошивки (сборка — агент, прошивка — пользователь)

**Инструмент:** в этом дереве есть `GROOVEPUTER_BLOCK_HIST` (`[BLOCK] p50/p95/p99/max`, бюджет 23 219 мкс) и `[PERF] audio/peak/underruns/freeInt/largest/dsp=voices/drums/sampler/fx`. Описанного в `docs/audio-timing-probe.md` пробника `GROOVEPUTER_AUDIO_TIMING_PROBE` **в этом дереве нет**: он лежит незакоммиченным в основном worktree (ветка `feature/20260929-m0-musical-play-baseline`). Выбор — решение D6; по умолчанию используем `BLOCK_HIST`.

**Образ:** release-флаги из этапа 1 + `-DGROOVEPUTER_BLOCK_HIST=1`, `BUILD_PATH=build/felucca-measure`. Записать SHA-256 `.bin`. **Не прошивать**: передать путь и хеш пользователю.

**Сценарии** (по `experiments/felucca_analog/integrated/SCENARIOS.md`, 60 с каждый, один проект, 120 BPM, одинаковые паттерны). Движок E ∈ {TB303, SH101, WAVEMORPH, DUAL OSC (пресет INIT), DUAL OSC «худший» (INIT, затем Wave = `Sub`, Drive = 40: ветка `analog_render_x` + drive; в бенче раунда 2 SUB-пресет был самым дорогим, 2,75 %)}:

| # | Состав | Что считаем |
|---|---|---|
| S1 | Synth A = E, бас 16 шагов, без барабанов | стоимость 1 экземпляра |
| S2 | A и B = E, разные линии | 2 экземпляра (максимум «полифонии») |
| S3 | S2 + барабаны | — |
| S4 | S3 + distortion, delay, reverb | худший штатный случай |
| S5 | Во время S4 смена A: SH101 → DUAL OSC → WAVEMORPH → DUAL OSC → TB303, по 5 с | кроссфейд (два движка на треке) и heap |
| S6 | S4 + генерация паттерна во время игры | пики |
| S7 | Stop при удерживаемых нотах | висящие ноты |

**Что записывать** (агент парсит лог пользователя в `docs/dsp/felucca/FIRMWARE_MEASUREMENT.md`): среднее и пик `audio %`, `[BLOCK]` p95/p99/max, `underruns`, `dsp voices` мкс, `freeInt` и `largest` до, во время и после S5, а также минимальный `freeInt`.

**Арифметика бюджета (предсказание, проверить замером):** блок 512 / 22 050 = 23 219 мкс. По изолированному бенчу DUAL OSC стоит ~2,3 % на экземпляр (~530 мкс на блок), SH101 8 %. Ожидание: в S2 DUAL OSC ×2 по `dsp voices` дешевле SH101 ×2 примерно на 10 % бюджета. Если это не так, разница — в обёртке `process()` (два виртуальных вызова на сэмпл) или в промахах кэша flash по таблицам. Тогда, и только тогда, отдельной задачей рассмотреть копию `SINE` в DRAM (2 050 Б) или пакетный `processBlock`.

**Приёмка (пороги — решение D7; предложение по умолчанию):** `underruns = 0` во всех сценариях; в S4 с DUAL OSC `[BLOCK] max` < 80 % бюджета (18 575 мкс) и не хуже, чем тот же сценарий с SH101; после S5 `freeInt` вернулся к исходному ±1 КБ (нет утечки heap при смене движка); `largest` не упал ниже текущего минимума `BASELINE.md`.

### Этап 8 (условный, решение D1). Путь децимации 44,1 → 22,05

Сначала **слепое A/B**: агент собирает пакет скриптом `experiments/felucca_analog/blind/make_blind.py` из ветки эксперимента (native vs DEC44 на мелодиях с транспозицией вверх: алиасинг виден на MIDI ≥ 100). Пользователь слушает и решает.

**Если выбран native (по умолчанию):** этап пропускается; в `src/dsp/felucca/README.md` записать решение и ссылку на результаты A/B.

**Если выбрана децимация** (отдельный план; ниже только оценка):
- второй TU с `fe_tables.h` на 44 100 (из генератора upstream; `static`, коллизий нет), рендер 2 × 32 сэмпла на 32 выходных;
- FIR 145 отводов, Kaiser β 5,65, коэффициенты `static const float[145]` во flash (580 Б); история на экземпляр 144 float = 576 Б heap (или int16, 288 Б, с повторной проверкой подавления −58 дБ);
- стоимость по бенчу: 11,5 % на экземпляр, 23 % на A+B. Сначала повторить S4 этапа 7, и только при `underruns = 0` и `[BLOCK] max` < 80 % принимать;
- хеши этапа 2 меняются: это смена звука, а не регрессия. Нужна новая фикстура рядом со старой, а сохранённые сцены должны грузиться без изменений параметров.
- Дешевле: half-band FIR ~31 отвод (~4× меньше MAC). **Не измерено**, требует отдельного бенча на железе.

### Этап 9. Документация

**Файлы:**
- `MANUAL.md` §4: добавить `DUAL OSC` в список движков и подраздел: что это (Felucca ANALOG: два band-limited осциллятора, формы Saw/Square/Tri/Sine/PWM/Sync/Sub, drive и SVF-фильтр), MAIN = Preset/Cutoff/Reso/Decay, MORE = Wave/Drive, `Enter` на Preset открывает список из 13 пресетов, `a/z` на Preset шагают на 1; ограничения: ноты выше MIDI 122 играются как 122, нет фильтровой огибающей, accent меняет только громкость, начало ноты квантуется до 1,45 мс; совместимость: сцены с DUAL OSC не открываются прошивками старше v0.9.20 (валидатор отвергает незнакомое имя);
- `src/ui/docs/keys.md:429`: строка уже есть, сверить формулировку с фактическим поведением;
- `src/ui/global_help_content.h`: сейчас про Preset-попап DUAL OSC ничего нет. Добавить одну строку в раздел KNOBS/MORE, если в соседних страницах справки есть строка про `Enter` на TYPE/PRESET; если нет, не добавлять (управление не меняется), записать причину в отчёт. `tests/test_global_help_content.cpp` должен остаться GREEN;
- `keys_sheet.md`: сейчас про SEQTRAK; управление не меняется, поэтому не трогать (отметить в отчёте);
- `docs/releases/<версия>_DUAL_OSC_PRODUCT.md`: что изменилось (флаг убран, тесты, NOTICES, замер); номер версии назначает пользователь;
- `agents_guide.md`: одна строка в Architecture Snapshot: `src/dsp/felucca/*` — сторонний код (MIT), правки только через `tools/felucca/` и `FORK.diff`.

**Приёмка:** `docs-keeper` подтверждает синхронизацию; `test_global_help_content` GREEN.

## 4. Риски

**Realtime-аудио**
- Блочный рендер внутри посэмпльного `process()`: на каждом 32-м сэмпле всплеск (~40–69 мкс на блок по бенчу). На блок 512 это 16 всплесков, суммарно уже учтено в 2,3 %. Риск низкий.
- Таблицы во flash: промах кэша при одновременной работе UI или SD может дать редкий пик. Видно только в `[BLOCK] max` и в S6. DRAM не тратить, пока нет замера.
- Гонка UI ↔ аудио при загрузке пресета: пишется ~12 полей `fa_inst`. Сейчас под `withAudioGuard`; этап 4 закрепляет это тестом.
- `calloc` в конструкторе не на аудиопотоке, но при фрагментации может вернуть `nullptr`: голос молча не звучит. Это деградация, не падение. В MANUAL не писать; для отладки в будущем можно добавить счётчик.

**Память (DRAM-only)**
- Статический DRAM ≈ 0 (проверяется в этапе 1). Heap: ~0,6 КБ на экземпляр (уточнить), до 4 одновременно во время кроссфейда A и B.
- Децимация (этап 8) добавила бы ~0,6 КБ heap на экземпляр и 23 % CPU на A+B. Это главный риск всей линии, если выбрать её на слух.
- Изменение DRAM от параллельной линии (незакоммиченный DRAM-патч) смещает базу: замеры этапа 1 делать только после его коммита.

**MIDI-тайминг**
- Начало и конец ноты применяются на границе 32-сэмпльного блока: задержка 0–1,45 мс, не синхронно с TB303/SH101 на другом треке (у них начало сэмпл-точное). MIDI OUT не затронут: он идёт отдельным путём. Тест 3.7 фиксирует верхнюю границу. Уменьшение (рендер частичными блоками `n < CTL`) — отдельное решение, оно меняет звук и хеши.

**Совместимость**
- Изменение числа пресетов (13) или диапазона Decay (30–2400 мс) молча переинтерпретирует все сохранённые сцены. Любое такое изменение только со сменой `kSynthStateSchemaVersion` и миграцией (D3).
- Переименование без алиаса сломает загрузку сцен v0.9.20–v0.9.38.

## 5. Проверка пользователем на железе (не смешивать с host-тестами)

Агент собирает образ и сообщает путь и SHA-256. Прошивает пользователь.

1. Загрузка: приложение стартует, `[PERF] underruns=0` в простое 30 с.
2. Synth A → MORE → `Enter` на TYPE: в списке есть `DUAL OSC` (или новое имя по D2), выбор применяется во время игры без щелчка громче обычного кроссфейда.
3. MAIN: `Enter` на Preset открывает 13 пресетов, Up/Down предпрослушивает, `Esc` отменяет без изменений, `a/z` шагают на 1.
4. Пройти все 13 пресетов на одном басу: нет тишины, нет треска и «цифровой грязи» на низах; записать, какие пресеты заметно громче или тише TB303 (D4).
5. Высокие ноты: мелодия в MIDI 96–122 — на слух оценить алиасинг (вход в D1); нота выше 122 звучит как 122, а не другой высотой.
6. Slide и accent в паттерне: слайд глайдит, accent громче.
7. A и B оба DUAL OSC + барабаны + FX, 5 минут: нет пропусков звука; снять лог для этапа 7 (сценарии S1–S7).
8. Сохранить проект с DUAL OSC на A и B (изменённые ручки), перезагрузить устройство, загрузить: звук и ручки те же.
9. Загрузить проект, сохранённый ранее на текущей прошивке устройства (0.9.58-dev `fe761bf3`), если в нём есть DUAL OSC: открывается, звук тот же.
10. Слепое A/B (этап 8): native vs децимация, вердикт.

Только пользователь может написать «hardware accepted».

## 6. Точки остановки

- После этапа 1: если Δ DRAM > 256 Б или таблицы не перегенерировались побайтно.
- **Перед этапом 5:** нужны решения D2 и D5.
- **Перед этапом 7:** нужно решение D6; затем пользователь прошивает образ и присылает лог.
- **Перед этапом 8:** слепое A/B и решение D1.
- **Перед любым изменением пресетов или уровня:** решения D3 и D4 (в этом плане по умолчанию ничего не меняется).

## 7. Открытые решения пользователя

- **D1. Частота рендера.** Нативные 22,05 кГц (2,3 % CPU на голос, алиасинг на MIDI ≥ 100 примерно в 9 раз выше эталона по медиане) или 44,1 кГц + FIR-децимация (11,5 % на голос, 23 % на A+B, алиасинг как у эталона). Решается слепым A/B на слух. По умолчанию — native, как сейчас.
- **D2. Имя в UI.** Оставить `DUAL OSC`, или `ANALOG` / `FELUCCA`? В сцене при любом выборе хранится `"DUAL OSC"`; новое имя добавляется как алиас.
- **D3. Набор пресетов.** (a) оставить 13 (INIT + 12 библиотечных) — без риска совместимости; (b) заменить на 4 пресета раунда 2 (INIT, DUAL SAW, DEEP BASS, ACID LEAD); (c) объединить. Варианты (b) и (c) меняют число опций и требуют `kSynthStateSchemaVersion = 2` с миграцией v1. Тогда прошивки до этой версии перестанут открывать новые сцены целиком. По умолчанию — (a).
- **D4. Уровень.** `engineOutputGain = 0.44` откалиброван по SH101. Аудит показал, что DUAL OSC `ACID` на MIDI 48 на 14,6 дБ громче TB303 `Classic Acid`. Оставить, перекалибровать по TB303 или выравнивать по пресетам? Любое изменение меняет хеши этапа 2 и звук сохранённых проектов.
- **D5. Флаг `GROOVEPUTER_FELUCCA_ANALOG`.** Удалить (движок безусловный, host-тесты видят его по умолчанию — рекомендовано) или оставить как аварийный выключатель, включённый во всех сборках и тестах?
- **D6. Инструмент замера.** Достаточно `GROOVEPUTER_BLOCK_HIST` + `[PERF]` (есть в этом дереве), или сначала перенести `GROOVEPUTER_AUDIO_TIMING_PROBE` из незакоммиченного основного worktree? Перенос затронет `GroovePuter.ino` и `audio_mutation_gate.h`, то есть станет отдельной задачей.
- **D7. Пороги приёмки CPU.** Предложено: `underruns = 0`, `[BLOCK] max` < 80 % бюджета в S4 и не хуже SH101. Подтвердить или задать свои.
- **D8. Атрибуция.** URL upstream Felucca-Engines (в материалах эксперимента его нет). Нужна ли строка атрибуции на устройстве (справка или About) или достаточно NOTICES в репозитории и релизном пакете?
- **D9. Объём звука.** Подтвердить, что фильтровая огибающая (`fenv` библиотечных пресетов сейчас игнорируется — у пресетов `ACID`, `PLUCK` и `BRASS` нет фильтрового «квака»), accent на фильтр и настраиваемый глайд остаются вне этого плана.
- **D10. Номер версии** для release note.

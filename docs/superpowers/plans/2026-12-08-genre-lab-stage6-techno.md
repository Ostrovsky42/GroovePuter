# Genre-lab, этап 6.1: семейство Techno (detroit / dub / industrial)

Дата: 2026-12-08. Автор плана: planner.
Worktree: `miniacid-genre-lab`, ветка `agent/20261208-genre-lab-stage6-techno` от `agent/20261208-genre-lab-stage4-generator` (PR #525, `660c2ead`, ещё не смержен в `main`).
Кто пишет код: **Claude сам** (у Codex нет права записи в этот worktree). После каждого этапа — агент `reviewer` (APPROVED / CHANGES REQUIRED), host-проверки — `hw-tester`, документация — `docs-keeper`. Коммиты и push — только по явной просьбе пользователя, стейджить явные пути (`git add -A` нельзя: тесты пишут артефакты в cwd). Rebase не использовать; когда #525 смержится — `git merge origin/main`.

## Цель

Проверить, видят ли метрики genre-lab разницу между жанрами (положительный контроль House `base` против Techno), и, если видят, сделать append-only рецепт Techno, у которого бочка и свинг измерены по корпусу, а снейр/клэп, хэты (и, по решению Q4, перкуссия) взяты из знаний о жанре. Затем слепой ABX House Corpus против Techno Corpus на SEQTRAK.

## Не входит

- UK Garage, Acid, остальные семейства (PLAN.md: одно семейство в работе).
- Миграция Techno BASE (recipe 0) на профиль; любые изменения существующих рецептов, их ID, сидов, golden.
- Рецепт Reggae/5 `Dub Techno` (он живёт в режиме Reggae, `generation_profile.cpp`, строка `Reggae, 5`) — даже если корпус dub techno наберётся, это отдельное решение.
- Новые детекторы, ADTOF, правка `min_event_vel`, `protected_threshold` и других порогов.
- Измерение перкуссии, райда, баса, гармонии (нет надёжного детектора; ride/crash в секвенсоре нет лейна, `CONTRACT.md`).
- Изменения клавиш и экранов; свинг, который пишет G (по умолчанию S1, см. Q6).
- CI-job валидации (PR-5).
- Прошивка устройства и «hardware accepted» — только пользователь.

## Что проверено при планировании (факты)

### Данные (посчитано 2026-12-08 по `data/jamendo/autotagging_genre.tsv`, `data/audio/`, `data/audio/styles.jsonl`)

| Что | Всего в Jamendo | ≥ 90 с | Артистов | После лимита 3/артист | Уже на диске (70 архивов из 100) |
|---|---|---|---|---|---|
| тег `techno` | 2179 | 2072 | 340 | 714 | 796 треков, 288 артистов, 585 после лимита |
| `techno` + `industrial` | 109 | 99 | 26 | 49 | 39 |
| `techno` + `minimal` | 106 | 104 | 27 | 57 | 38 |
| `techno` + `dub` | 22 | 17 | 8 | 14 | 6 |
| `techno` + `house` | 425 | 404 | 87 | 176 | 140 |
| тег `industrial` (любой) | 696 | 655 | 137 | 266 | 39 (только те, что с `techno`) |
| тег `dub` (любой, в основном реггей-даб) | 445 | 433 | 108 | 222 | 15 |

- **Тегов `detroit`, `dubtechno`, `industrialtechno` в Jamendo нет.** Ближайшее — `industrial` (индастриал вообще, не индастриал-техно), `dub` (реггей-даб), `minimal`.
- **В Discogs-400 нет стиля Detroit Techno** и нет Industrial Techno. Есть `Techno`, `Dub Techno`, `Minimal Techno`, `Deep Techno`, `Hard Techno`, `Industrial` (индастриал как жанр), `EBM`, `Schranz`, `Tech House`.
- Discogs top-1 среди 796 треков с тегом `techno` на диске: `Techno` 148, `House` 75, `Trance` 70, `Ambient` 58, `Electro` 46, …, `Industrial` 16, `Minimal Techno` 10. Тег автора `techno` широкий.
- Оценка корпуса по уже посчитанным стилям (**приближённо**: в `styles.jsonl` хранятся только top-5 и три House-стиля, полного вектора нет), политика `both`, `min_style_prob 0.25`, `min_margin 0.05`:

| Вариант (стиль Discogs, теги) | Только соседи по семейству | + соперники из House (House, Deep House, Tech House, Minimal Techno, Hard Techno) и исключение треков `house.base` |
|---|---|---|
| `techno.base` (`Techno`, `[techno]`) | 166, 103 артиста, 154 после лимита | **117, 83 артиста, 114 после лимита** |
| `techno.dub` (`Dub Techno`, `[techno, dub, minimal]`) | 14 | **10** |
| `techno.industrial` (`Industrial`, `[techno, industrial]`) | 13 | **13** |

- Дальше отсев по темпу (у House 23–25% треков отсеялись по нестабильности темпа): ожидаемо **около 85–90 источников `techno.base`**, у `dub` и `industrial` — меньше 12.
- Оставшиеся 30 архивов добавят не больше ~22% (714 против 585 кандидатов после лимита): `dub` и `industrial` всё равно около 12–17, **до 30 не дотягивают**.
- **Вывод прямо: detroit / dub / industrial по ≥ 30 треков не набрать.** Detroit недоступен вообще (нет ни тега, ни стиля); dub и industrial — около 10–17 при пороге 30; к тому же Discogs `Industrial` — не индастриал-техно. План рассчитан на **один вариант `techno.base`**; `dub` и `industrial` остаются в конфиге, чтобы NO-GO был записан процедурой, а не решён заранее.
- Пересечение с House: 9 треков, проходящих `Techno ≥ 0,25`, уже в `house.base` (155 источников; отбор House не сравнивал House с Techno). 18 артистов `house.base` есть среди кандидатов Techno (38 треков). 17 из 155 источников `house.base` помечены тегом `techno`.
- Время прогонов (по логам House): `styles` — 453 трека за ~5 мин (CPU); `analyze` — ~42 с на трек (beat_this + demucs + bands + basic-pitch), ~2 ч на 170 треков; стемы занимают ~55 МБ на трек (`out/bars` 8,7 ГБ). На диске свободно 252 ГБ. ОЗУ в момент планирования: 5 ГБ доступно из 37 — перед фоновым `analyze` проверить `free -g`.

### Прошивка

1. **У Techno (`GenerativeMode::Techno = 10`) только BASE** (`tests/test_gf2_0r_recipe_catalog.cpp`: `{Techno, {0,…}, 1}`). Профиль BASE: `kFeelStraightDrive`, коридор 124–146 BPM, по умолчанию 134 (`generation_profile.cpp`, строка `Techno, 0`).
2. Свободный ID — **23** (`kHouseCorpusRecipeId = 22` последний; `recipeCount()` считает ID непрерывными, значит 23 обязан получить строку в `kGenreRecipes`).
3. Маршрут: Techno BASE идёт в `Stage7Composition` через `stage14BaseGenre`; неизвестный рецепт — `default: return Legacy` (`selectStrongRhythmRoute`, `strong_rhythm_migration.cpp`). Нужен явный `case 23` → `Stage7Composition` только для Techno, как у `kHouseCorpusRecipeId`.
4. Идиома Techno BASE — **dub-techno**: `variantFor` case 10, `if (recipe != 0) return nullptr;`, чередование `k_dub_deep_chord` / `k_dub_minimal_space` по чётности `press` (`genre_idiom.h:167-169`). Без правки `variantFor` рецепт 23 не дойдёт до `GenreIdiom::apply` и барабаны не будут записаны.
5. Барабаны пишутся идиомой, только если G заменяет барабаны (`replaceDrums ? &nextDrums : nullptr`, `strong_rhythm_migration.cpp:1314-1315`); вызов House 22 — `genre_idiom.h:822-823`.
6. Гармония: `kMaxCurrentRecipeId = 22`; рецепт > 22 → `Invalid` (`genre_harmonic_policy.cpp`). У Techno BASE гармонической политики нет: `mapBaseMode(10)` → false → `Unsupported`. Значит рецепт 23 должен давать то же `Unsupported` для Techno (паритет с BASE), а `tests/test_hgs_genre_policy.cpp` (сейчас Invalid с 23) сдвигается на 24 — изменение контракта, не golden.
7. Ритмические архетипы: `kTechnoBase` (`rhythm_selection.cpp:107`); рецепт 23 упадёт туда без правки (как House 22 в `kHouseBase`).
8. Заголовок профилей `src/generated/genre_lab_profiles.generated.h` — один вариант, типы и данные в одном файле; `tests/test_genre_lab_profiles_header.cpp:10` утверждает `kVariantCount == 1`; `scripts/genre-lab/tests/test_codegen_priors.py:147-155` перегенерирует заголовок одной командой (`--profiles … --variants house.base --priors …`) и сравнивает с файлом.
9. `codegen` принимает один `--profiles` и один `--priors` (`cli.py:340-342`). Для двух семейств из двух `profiles.json` нужна доработка.
10. `codegen`: `MEASURED_ROLES = (kick,)`; ключи `velocities` и `snare_voices` фиксированы (`VELOCITY_KEYS`, `VOICE_KEYS`); пустой `protected` снейра допустим (маска 0), клетка не может терять защищённый шаг. Перкуссии (RM/MT/HT) в `DrumPriors` нет.
11. `tools/gen_probe/compare_takes_between_builds.sh`: список `RECIPES` зашит, House — `"9:0"` (без 22). Для этапа 6 «старые» — это уже и House 22, иначе регрессия Corpus не ловится. База сравнения должна содержать рецепт 22 (`535dd808` или новее).
12. Baseline Techno BASE (`docs/design/2026-12-04-genre-lab-baseline.md`): MATERIAL diversity 4/8, GENRE **1/8** (позиции шагов одинаковы во всех 8 дублях). Аудит 2026-11-10: у Techno 4/4 бочки только в 50% тактов. Оба замера на старых сборках; текущее состояние **не перемерено**.
13. Пресет SEQTRAK выбирается по режиму и задаёт только CC синтов A/B (`src/midi/genre_sound_preset.h`), не барабанный кит. У House и Techno разные пресеты.
14. Song TAKE: `press = seed | 1` всегда нечётный (отчёт этапа 4) — с колодой из 6 китов там достижимы только 3. При нечётном размере колоды (5 или 7) нечётные `press` проходят все киты, а соседние TAKE никогда не совпадают.
15. `run_styles` пропускает треки, уже записанные в выходной файл (`corpus.py:68-74`), и хранит только top-5 + стили текущего конфига. **Повторный прогон в `data/audio/styles.jsonl` не досчитает Techno-стили** — нужен новый файл.
16. `select` сравнивает стиль только с соседями из того же конфига (`corpus.py:119-121`): трек House 0,35 / Techno 0,30 пройдёт в `techno.base`. Отсюда пересечение корпусов (9 треков).

## Уроки House, которые меняют план

- **Детекторы надёжны только для бочки и свинга.** Для Techno это хуже, чем для House: 4/4 бочка у House и Techno одинакова, а то, чем Techno отличается на сетке (нет или мало клэпа, плотные 16-е хэты с акцентами, райд, перкуссия, прямой свинг, роллинг-бас), почти целиком лежит в недостоверных или неизмеряемых ролях. Следствия:
  1. Из корпуса Techno генератор получит то же, что у House: защищённую бочку, её клетки и плотность, свинг. Всё характерное будет priors. Название `Corpus` для Techno честно только наполовину — в заголовке и MANUAL это пишется прямо.
  2. Положительный контроль может провалиться не потому, что метрики слепы вообще, а потому, что жанровая разница лежит в ролях, которые детектор не видит. Поэтому в контроле обязательна абляция по ролям (только бочка; все роли) и сравнение свинга — с ожиданиями, записанными до прогона.
  3. Выравнивание по якорям: бочка 0/4/8/12 и офбит-хэт инвариантны к сдвигу на 4 шага; сдвиг исправляет только снейр 4/12. Если клэпа в Techno мало, ошибки сильной доли у Techno не исправятся, снейр «размажется» по 0/8 и 4/12. Это артефакт, который может дать ложное разделение в контроле — проверяется диагностикой (доля повёрнутых источников, симметрия снейра 0/8 против 4/12) и отрицательным контролем.
- **Вариант внутри семейства может оказаться неразделим** — заложены NO-GO по варианту и сценарий «один вариант» (он и ожидается по данным).
- **Ревью ловит баги, невидимые по host-GO** — заложены тесты достижимости всех клеток priors и «соседний G другой» по реальному пути MATERIAL и Song TAKE (этап 4T-D).
- **Сборка:** `scripts/build.sh` копирует проект вместе с `scripts/genre-lab/data` (десятки ГБ) — собирать только из чистого `git worktree` без данных; для устройства — `scripts/build_cardputer_dynbuffers.sh`.
- **Критерии GO пишутся до прогона и коммитятся отдельно от результата** (по просьбе пользователя). Пороги не подгоняются; рецепты append-only; существующие ID и golden не меняются; в аудио-callback ничего.

## Этапы

Обозначения: `T2` … `T5` — этапы 2–5 PLAN.md для Techno, `PC` — положительный контроль. Каждый этап: артефакт, GO/NO-GO, ревью, точка остановки.

### Этап 0. Решения и предрегистрация (≈ 1 ч, Claude)

Файлы: `scripts/genre-lab/config/techno.yaml` (новый), `scripts/genre-lab/config/control_house_techno.yaml` (новый), `scripts/genre-lab/docs/PLAN.md` (раздел «Этап 6.1 Techno: критерии»).
- `techno.yaml` — копия `pilot_house.yaml` с отличиями только там, где их требует семейство: `family: techno`; `bpm_range: [120, 150]` (Q2); варианты `techno.base` (`[techno]`, `Electronic---Techno`), `techno.dub` (`[techno, dub, minimal]`, `Electronic---Dub Techno`), `techno.industrial` (`[techno, industrial]`, `Electronic---Industrial`); новые `corpus.rival_styles` (Q3): `Electronic---House`, `Electronic---Deep House`, `Electronic---Tech House`, `Electronic---Minimal Techno`, `Electronic---Hard Techno`; `corpus.exclude_manifest` — `profile_sources.csv` House (Q3). `anchors`, `segment`, `profile.*` (включая `min_event_vel: 0.5`, `active_requires: kick`), `validate.*` — **как у House**, чтобы контроль сравнивал одинаково обработанные данные.
- `control_house_techno.yaml` — те же `anchors/segment/profile/validate`, варианты `house.base` и `techno.base`.
- В PLAN.md записываются критерии GO этапов T2, PC, T3, T4, T5 из этого плана **до** любого прогона. Отдельный коммит (по просьбе пользователя).
**Точка остановки SP0:** пользователь отвечает на Q1–Q9 (ниже) до начала T2.

### Этап T2. Корпус Techno (≈ 2–3 ч, из них ~15 мин фоном; Claude)

Код (`scripts/genre-lab/`):
- `corpus.py`: `rival_styles` — стили, которые участвуют только как соперники в `margin` (вариантов не образуют); `run_styles` сохраняет их вероятности (`keep` += `rival_styles`). `exclude_manifest` — треки из списка не попадают в корпус (причина `excluded_other_family` в отчёте).
- Тесты (pytest): трек с `Techno 0,30 / House 0,35` при `rival_styles: [House]` не проходит; без `rival_styles` — проходит (регрессия старого поведения); исключённый трек не попадает и считается в отчёте; `pilot_house.yaml` без новых ключей даёт побайтно тот же `manifest.csv`, что в `docs/design/2026-12-06-genre-lab-stage2-corpus/`.

Прогон:
```
cd scripts/genre-lab
PYTHONPATH=src python3 -m gplab selfcheck --config config/techno.yaml --models data/models   # все стили и соперники найдены
data/venv-ml/bin/python scripts/fetch_subset.py --tsv data/jamendo/autotagging_genre.tsv \
  --config config/techno.yaml --out data/audio --tars 70 --budget-gb 3   # те же 70 архивов (кэш tar_index); докачает техно-треки, отрезанные лимитом артиста вместе с House
PYTHONPATH=src data/venv-ml/bin/python -m gplab styles --candidates data/audio/subset_candidates_techno.csv \
  --audio-root data/audio --models data/models --config config/techno.yaml \
  --out data/audio/styles_techno.jsonl            # НОВЫЙ файл (факт 15), фоном ~10–15 мин
PYTHONPATH=src python3 -m gplab select --candidates data/audio/subset_candidates_techno.csv \
  --styles data/audio/styles_techno.jsonl --config config/techno.yaml --out out/corpus_techno
```
**Ловушка (проверено):** `fetch_subset.py` всегда пишет `<out>/subset_candidates.csv` (`fetch_subset.py:170`) и затрёт список кандидатов House. До запуска: добавить флаг `--candidates-out` (по умолчанию старое имя) и запускать с `--candidates-out data/audio/subset_candidates_techno.csv`; либо сначала скопировать файл House. Это часть кода этапа, с тестом на имя по умолчанию.

Артефакты: `docs/design/2026-12-XX-genre-lab-techno-stage2-corpus.md` + `…-techno-stage2-corpus/manifest.csv`, `selection_report.json` (только ID и метрики, без аудио).
**GO T2 (записан до прогона):** `techno.base` ≥ 30 треков после лимита артиста и исключения `house.base`. Варианты < 30 — NO-GO, откладываются, вручную не добираются. GO по PLAN.md «≥ 2 варианта» для Techno **не ожидается**: при одном варианте действует сценарий «один вариант» (как у House) — его применение требует согласия пользователя (Q1).
Ожидание по оценке выше: `techno.base` ≈ 110–120, `dub` ≈ 10, `industrial` ≈ 13.
**SP1:** сколько вариантов идёт дальше (ожидаемо один).

### Этап T2b. Анализ аудио (фоном ≈ 2–2,5 ч CPU, ~6–7 ГБ стемов)

```
PYTHONPATH=src nice -n 10 data/venv-s3/bin/python -m gplab analyze --manifest out/corpus_techno/manifest.csv \
  --audio-root data/audio --config config/techno.yaml --out out/bars_techno > out/analyze_techno.log 2>&1
```
Детектор — `bands`, как у House (Q5), иначе контроль сравнивает разные детекторы. Перед запуском `free -g` (demucs на CPU — несколько ГБ). Результат: доли `ok / rejected_tempo / error` в отчёт T2.
NO-GO: после отсева по темпу < 30 источников `techno.base` → линия Techno останавливается до решения пользователя (порог темпа не ослабляется).

### Этап PC. Положительный контроль метрик разделения (≈ 1 ч после T2b; Claude)

Вопрос: видит ли конвейер (`bands`, `min_event_vel 0.5`, `active_requires kick`, якоря House, метрики `holdout`) разницу между заведомо разными жанрами. Если нет — вывод «deep ≈ base» нельзя считать свойством данных.

Данные:
- `house.base` — `out/bars_merged/house.base` (155 источников, ровно те, что дали профиль Corpus);
- `techno.base` — `out/bars_techno/techno.base` после T2b (без треков `house.base` по построению).
Обработка одинаковая (`control_house_techno.yaml`). Команда — та же, что дала вывод про deep:
```
mkdir -p out/bars_control && ln -s ../bars_merged/house.base out/bars_control/house.base \
  && ln -s ../bars_techno/techno.base out/bars_control/techno.base
PYTHONPATH=src python3 -m gplab holdout --bars out/bars_control --config config/control_house_techno.yaml \
  --out out/control_pc --seeds 10      # n = 8 треков на вариант на сид, как у deep
```

**GO PC (записан до прогона):** accuracy (доля отложенных треков, отнесённых к своему жанру) для **обоих** вариантов: медиана по 10 сидам ≥ 0,75 **и** p10 ≥ 0,625 (5 из 8). Для сравнения: `deep` против `base` дал p50 0,50, p10 0,35.

**Отрицательный контроль (условие валидности, записан до прогона):** `house.base` делится на две псевдо-группы случайно **по артистам** (seed 42, артист целиком в одной группе), та же команда. Accuracy обеих групп: медиана ≤ 0,625. Если отрицательный контроль «различает» случайные половины, метрика видит идентичность артистов/треков, и положительный результат недействителен. Скрипт разбиения — `scripts/split_control.py` (новый, с тестом).

**Диагностика (не GO; ожидания записаны до прогона):**
| Признак | Ожидание по знанию о жанре |
|---|---|
| accuracy только по бочке (`role_weights: kick 1, остальные 0`, отдельный конфиг) | < 0,75: у обоих жанров 4/4 бочка |
| свинг профиля | Techno ниже House минимум на 2 п.п. (House 53,9) |
| снейр 4/12 | у Techno ниже, чем у House (0,82 / 0,83) |
| плотность бочки | близко (у Techno допускается выше из-за роллинг-бочки) |
| доля повёрнутых при выравнивании источников и снейр 0/8 против 4/12 у Techno | артефакт выравнивания, если снейр на 0/8 ≥ 0,3 |
| fidelity, identity | записываются, не GO |
Чувствительность: повтор PC без треков `house.base` с тегом `techno` (17) и без треков 18 общих артистов (38) — если GO держится только на них, это записывается.

Артефакты: `docs/design/2026-12-XX-genre-lab-positive-control.md` + `…/calibration.md`, `calibration.json`, `profiles_train.json` (агрегаты).

**Если PC FAIL (или отрицательный контроль не прошёл):** линия Techno **останавливается до решения пользователя** (SP2). В `PLAN.md` и `2026-12-08-genre-lab-stage3-merged-corpus.md` вывод про `deep` переписывается: «разделение не доказано: метрики не различают и заведомо разные жанры» вместо «deep ритмически не отличается от base». Варианты для пользователя: (а) Techno по методу House без проверок разделения (бочка + свинг из корпуса, остальное priors); (б) отдельная работа над признаками (свинг и плотность хэта в метрике, микротайминг, бас относительно бочки) до любых семейств; (в) остановить расширение genre-lab.
**Если PC GO:** вывод про `deep` сохраняется с пометкой «метрики разделяют House и Techno на n ≈ 8 треков; deep от base — нет». Если GO держится только на недостоверных ролях (бочка-абляция < 0,75), это записывается: метрика видит жанр через снейр/хэт/бас детектора, а не через бочку.
**SP2:** вердикт PC пользователю, до профиля Techno.

### Этап T3. Профиль и калибровка Techno (≈ 1–2 ч; Claude)

```
PYTHONPATH=src python3 -m gplab profile --bars out/bars_techno/techno.base --config config/techno.yaml \
  --out out/profiles/techno.json --corpus-label jamendo-techno-2026-12
PYTHONPATH=src python3 -m gplab holdout --bars out/bars_techno/techno.base --config config/techno.yaml \
  --out out/holdout_techno --seeds 10
```
Ревью `profiles.json` глазами: бочка 0/4/8/12 ≈ 1, плотность бочки, клетки бочки, свинг; снейр/хэт/бас — только для записи (недостоверны).
**GO T3 (записан до прогона):** `protected` бочки = 0/4/8/12 (порог 0,9 и Wilson не меняются); calibration diversity и protected ≥ 90% сидов при стартовых порогах. Проверки разделения — не оцениваются (один вариант).
**Проверка порога `min_event_vel 0.5` на Techno (записана до прогона):** на тактах с бочкой ≤ 5,0 удара бочки на такт и ≥ 0,90 на каждой доле 0/4/8/12. Если не выполняется (например, перегруженная индастриал-бочка срабатывает на каждом шаге) — порог **не** подбирается, результат фиксируется, SP3.
Артефакты: `docs/design/2026-12-XX-genre-lab-techno-stage3/` (`profiles.json`, `profile_sources.csv`, `calibration.*`), отчёт.
**SP3:** пользователь смотрит профиль (бочка, свинг) до priors.

### Этап T4. Генератор Techno `Corpus` (рецепт 23) (≈ 1 рабочий день; Claude, ревью после каждого подэтапа)

#### T4-A. Priors и codegen для двух семейств (`scripts/genre-lab/` только)
- `config/priors/techno.base.yaml` (новый) — значения ниже, утверждает пользователь (SP4).
- `codegen`: несколько источников, например `--source PROFILES:VARIANT[:PRIORS]` (повторяемый); старые `--profiles/--variants/--priors` работают как раньше. Порядок вариантов — порядок аргументов; шапка перечисляет провенанс каждого варианта.
- Если Q4 = да: `DrumPriors` получает append-поле перкуссии (`percCells[]`, `percCount`, `velPerc`, голос RM); у House `percCount = 0`. Отказ codegen: клетки перкуссии на шагах защищённой бочки (по согласованию Q4), сумма весов ≠ 1, громкость вне 1..127.
- Тесты: заголовок с двумя вариантами компилируется `-Wall -Wextra -Werror`; два запуска побайтно равны; **блок `kHouseBasePriors` и `kHouseBase` (значения) совпадает с текущим заголовком построчно** (тест читает закоммиченный файл стадии 4 как эталон); `test_codegen_priors.py` перегенерирует заголовок новой командой; prior для `kick` или свинга у Techno → `PriorsError`; нечётный размер колоды хэтов Techno (если принят вариант с нечётной колодой).
- **SP4:** пользователь утверждает `techno.base.yaml` и смотрит сгенерированный блок Techno.

#### T4-B. Заголовок в прошивке без изменения поведения
- Перегенерация `src/generated/genre_lab_profiles.generated.h`; `tests/test_genre_lab_profiles_header.cpp`: `kVariantCount == 2`, источники ролей обоих вариантов (изменение контракта теста, записать в PR).
- Приёмка: host-тесты genre-lab зелёные; `compare_takes_between_builds.sh` (с `"9:0,22"`, см. T4-C) — 0 различий: House 22 после перегенерации звучит так же.

#### T4-C. Рецепт 23 (append-only), барабаны пока от Stage 7
- `genre_manager.h/.cpp`: `kTechnoCorpusRecipeId = 23`, строка `{23, "<имя>", {}, false, {}}` в конце `kGenreRecipes`.
- `generation_profile.cpp`: строка в конце `kProfiles` — копия Techno BASE с `recipe = 23`.
- `strong_rhythm_migration.cpp`: `case kTechnoCorpusRecipeId: if (mode == Techno) return Stage7Composition; break;`.
- `genre_idiom.h::variantFor` case 10: `recipe == 0 || recipe == 23` → те же dub-варианты по чётности `press`.
- `genre_harmonic_policy.cpp`: `kMaxCurrentRecipeId = 23`; рецепт 23 → `mapBaseMode` только для Techno (сейчас это `Unsupported`, как у BASE), для прочих режимов `Unsupported`. `tests/test_hgs_genre_policy.cpp`: 0..23, Invalid с 24.
- `tests/test_gf2_0r_recipe_catalog.cpp`: Techno `{0, 23}`, count 2, profiles 39, non_base 23 (только добавлением).
- `tools/gen_probe/compare_takes_between_builds.sh`: House `"9:0,22"` (Corpus теперь «старый»); комментарий — «каталог без рецепта под проверкой (23)». База сравнения — `660c2ead` (голова #525) или смерженный `main` с ним; не старее `535dd808`.
- Тесты: p0b golden PASS без ребейзлайна; `compare_takes_between_builds.sh` 0 различий (все 16 режимов, оба пути G, включая House 22); `test_genre_press_alternation`, `test_genre_reachability_matrix` (строка Techno/23: маршрут Stage7, идиома dub); сохранение/загрузка сцены с recipe 23 (host).
- **Замер SP5:** бас и Synth B рецепта 23 против BASE для k = 0..7 (MATERIAL и GENRE). Ожидание по аналогии с House 22 — совпадают. Если нет — решение пользователя (как SP2 этапа 4).

#### T4-D. Барабаны рецепта 23 из заголовка
- Новый `src/generation/idiom/genre_lab_techno_drums.h`: `applyTechnoCorpusDrums(...)`; переиспользует `draw`, `popcount16`, `pickCell` из `genre_lab_house_drums.h` **через include, без правки House-файла** (`git diff` по нему пустой — проверяет reviewer). Вызов в `GenreIdiom::apply` рядом с House 22: `generativeMode == 10 && recipe == 23 && drums != nullptr`.
- Без кучи, без изменяемых `static`, профиль по ссылке (стек задачи управления), `probability = 100`, `timing = 0`.
- Бочка: `protectedMask` всегда; клетка из измеренных клеток, фильтр плотности только для измеренной роли (уже так в `pickCell`). CALM — только защищённые.
- Снейр/клэп, хэты, (перкуссия) — из priors; колода китов фиксированная (константная соль), шаг по `press`; размер колоды нечётный (Q4/SP4), чтобы Song TAKE (`press` нечётный) проходил все киты.
- Тесты C++ `tests/test_genre_lab_techno_drums.cpp` (перебор как у House: press 0..63, deckSeed {0,1,7,0xFFFF}, такт, фраза {2,4}, живость, уровень) + подключение в `tests/run_host_tests.sh`:
  - защищённая бочка во всех тактах; детерминизм; CH и OH не на одном шаге; `probability 100`, `timing 0`;
  - **достижимость: каждая клетка снейра, каждый кит хэтов, каждая клетка перкуссии из priors выпадает хотя бы раз на NORMAL** (урок House: фильтр плотности отсекал подхваты);
  - **«соседний G другой» по реальному пути MATERIAL**: `deckSeed`, меняющийся вместе с `press` (как в `strong_rhythm_migration.cpp:1301-1310`), соседние нажатия меняют кит; 16 нажатий — 0 повторов подряд, все киты;
  - **Song TAKE**: только нечётные `press` — все киты достижимы, соседние TAKE различаются;
  - Techno BASE барабаны идиомой не трогаются; House 22 и DnB тесты зелёные.
- Плюс тот же замер **через эмиттер** (не модель): `gen_probe` MATERIAL 16 дублей рецепта 23 — 0 повторов кита подряд (скрипт в отчёте).
- Source-regression `tests/test_genre_lab_techno_drums_source.py`: нет `new/malloc/std::vector/std::string`/изменяемых `static`; `static_assert` на источники ролей `techno.base`.

#### T4-E. Замер GO
```
W=<абсолютный scratch>
bash tools/gen_probe/build.sh tools/gen_probe/genrefeatures.cpp "$W/gf"
for r in 0 23; do
  "$W/gf" --emit-takes-jsonl "$W/m_$r.jsonl" --mode techno --recipes $r --variant-name $r=techno.base \
     --takes 8 --phrase-bars 4 --p-level p3 --pattern-address 0xFFFF
  "$W/gf" --emit-takes-jsonl "$W/g_$r.jsonl" --mode techno --recipes $r --variant-name $r=techno.base \
     --takes 8 --g-path genre --g-address 0
done
cd scripts/genre-lab
for f in m_0 g_0 m_23 g_23; do
  PYTHONPATH=src python3 -m gplab validate --takes "$W/$f.jsonl" --profiles <T3 profiles.json> \
    --variants techno.base --config config/techno.yaml --out "$W/val_$f"
done
```
**GO T4 (записан до прогона):** рецепт 23, MATERIAL G: diversity и protected PASS; плотность бочки в пределах `mean ± sd` профиля `techno.base` и доля тактов с бочкой на любом незащищённом шаге ≤ 0,2 (то же правило, что у House; числа берутся из профиля T3, а не подбираются); старые рецепты (включая House 22) и golden без изменений; память ADV в норме. Recipe 0 записывается как контроль, для него условие не GO. GENRE G — записывается, FAIL = повод для разбора, не для порогов.
**Информационно (не GO):** `validate` с двумя профилями (`house.base` + `techno.base`): к какому жанру метрика относит дубли Techno 23 и House 22 (fidelity/accuracy). Если PC прошёл — это ранний признак, различимы ли генераторы; если нет — не интерпретируется.
**SP6:** FAIL → назад к T4-D; пороги не трогаются.

#### T4-F. Сборка, память, документация
- Из **чистого** `git worktree` без `scripts/genre-lab/data` (на базовом SHA и на HEAD): `scripts/build.sh`, `scripts/check_cardputer_dram_budget.sh` — `.dram0.data`/`.dram0.bss` без роста (ожидаемо 0), `kTechnoBase*` во flash (`nm -S`/`objdump -t`), дельта flash (ожидаемо +2–3 КБ код + ~350 байт данных). `scripts/build_seqtrak_midi_only.sh` собирается.
- Прошивка для устройства: `scripts/build_cardputer_dynbuffers.sh` на финальном SHA, дерево чистое, FS1B PASS, SHA256 файла. Прошивает пользователь.
- Документация (docs-keeper, тот же набор изменений): `MANUAL.md` — раздел «Techno variant `<имя>`» по образцу House (что измерено, что priors, что Rhythm row не влияет, G на DRUMS строит обычные барабаны); `src/ui/docs/keys.md` и `global_help_content.h` не меняются, если клавиш нет (проверить, что там нет перечня рецептов); `PLAN.md` (статус этапа 6.1), `CONTRACT.md` (codegen нескольких источников, перкуссия).

### Этап T5. Слепой A/B на SEQTRAK (пользователь, ≈ 1,5 ч)

**GO T5 (из PLAN.md, остаётся в силе):** ABX House Corpus (22) против Techno Corpus (23): **≥ 12 из 16** правильных (`ab-plan --mode abx --trials 16`).
Условия ABX — Q7 (рекомендация: только барабаны, синты A/B заглушены, одинаковый BPM 126 — входит в оба коридора: House 112–128, Techno 124–146, один барабанный кит SEQTRAK, одна громкость; свинг каждой руки — свой измеренный, округлённый, через FEEL). Иначе ABX выигрывается на темпе, пресете синтов и гармонии и ничего не говорит о генераторе.
Дубли: MATERIAL `G`, 4 такта, 8 на руку, `rec/abx/house.base__<k>.wav`, `rec/abx/techno.base__<k>.wav`.
**Предпочтение** Techno Corpus против Techno BASE (≥ 9/12 слепо) — вопрос Q8; рекомендация: провести слепо.
Если ABX < 12/16 при PASS метрик — по `AB_PROTOCOL.md`: «разница есть в данных, но не слышна»; назад к T4 (priors), а не к метрикам. Если и это не помогает — решение пользователя.
Отчёт: `docs/design/2026-12-XX-genre-lab-techno-ab.md` (p-значения, `answers.csv`, без ключа и аудио).

## Оценка трудозатрат и что идёт фоном

| Этап | Работа Claude | Фон | Пользователь |
|---|---|---|---|
| 0 | 1 ч | — | ответы на Q1–Q9 |
| T2 | 2–3 ч (код `rival_styles`/`exclude`, тесты, отчёт) | `fetch` ~10 мин, `styles` ~15 мин | SP1 |
| T2b | 15 мин | **`analyze` 2–2,5 ч** | — |
| PC | 1 ч + 20 мин отрицательный контроль | holdout ~минуты | SP2 |
| T3 | 1–2 ч | — | SP3 |
| T4 | ~1 рабочий день (A–F), 6 ревью | две чистые сборки ~20 мин каждая | SP4, SP5 |
| T5 | 30 мин (процедура, отчёт) | — | ~1,5 ч запись и прослушивание |
Итого: ~2 рабочих дня Claude + ~3 ч фона + ~2 ч пользователя. Самое длинное ожидание — T2b; на нём ничего другое не блокируется, кроме PC (T4-A codegen можно делать параллельно, priors-файл — после SP3).

## Риски и митигации

- **R1. Положительный контроль ничего не докажет в обе стороны.** House и Techno различаются на сетке в основном там, где детектор слаб; GO может держаться на артефактах (выравнивание, утечка баса в бочку), FAIL — на слепоте детектора, а не метрики. Митигация: отрицательный контроль по артистам, абляция «только бочка», диагностика выравнивания, ожидания записаны заранее; интерпретация — по таблице в PC, не после факта.
- **R2. Корпус Techno «грязный».** Тег `techno` в Jamendo широк (Discogs top-1 `Techno` лишь у 148 из 796). Митигация: политика `both` + соперники из House + исключение треков `house.base`; чувствительность без общих артистов.
- **R3. Выравнивание без клэпа.** Сдвиг на долю у Techno не исправляется, снейр размазывается. Для генератора неважно (снейр — prior), для PC — диагностика.
- **R4. `min_event_vel 0.5` выбран на House.** Перегруженная/длинная бочка индастриала может давать лишние события или терять доли. Митигация: проверка с критерием, записанным до прогона (T3); порог не подбирается.
- **R5. Генератор Techno — в основном priors.** ABX проверяет вкус priors и свинг больше, чем данные. Митигация: честная пометка в заголовке, MANUAL и отчёте; SP4 до прошивки.
- **R6. Регрессия House 22 при перегенерации заголовка или общем коде.** Митигация: построчный тест блока House, `compare_takes_between_builds.sh` с `"9:0,22"`, House-файл барабанов не правится.
- **R7. Дубль имени `Corpus` у двух ID** — возможна путаница в сценах и логах. Q9. Старая прошивка с recipe 23 откатит сцену в BASE (по коду `setRecipe`, не проверено на файле).
- **R8. MIDI-тайминг.** Плотные 16-е хэты + клэп + бочка + перкуссия (Q4) — до 5–6 нот на шаге (на SEQTRAK по USB; оценка всплеска не проверена). Текущий Techno BASE играет ~5 хэтов на такт. Проверка на железе (п. 4 ниже).
- **R9. Realtime-аудио.** Генерация — в задаче управления (quantized commit на границе такта), callback не трогается. Source-regression на отсутствие кучи и изменяемых `static`.
- **R10. Память.** +1 `VariantProfile` (~300 байт) и priors (~60–80 байт) во flash; DRAM 0 ожидаемо. Стек задачи управления: не копировать профиль, только ссылка.
- **R11. Сборка тянет десятки ГБ данных.** Только чистый `git worktree`.
- **R12. Лицензия.** Аудио MTG-Jamendo, веса Discogs-400 — некоммерческие; в репозиторий только агрегаты и ID.
- **R13. Нет второго исполнителя.** Код пишет тот же агент, что планирует и анализирует; reviewer после каждого подэтапа обязателен, тест-лист выше — его чек-лист.
- **R14. База ветки — несмерженный #525.** Если в #525 придут правки, `git merge` их в эту ветку (без rebase), перепрогнать `compare_takes_between_builds.sh`.
- **R15. ОЗУ при `analyze`.** В момент планирования доступно 5 ГБ из 37. Один процесс, `nice`, проверка `free -g`; при OOM (exit 137) — остановиться и сообщить, не перезапускать вслепую.

## Проверка пользователем на железе (отдельно от host/эмулятора)

1. Прошивка финального билда; GENRE → Techno: строка RECIPE листает `BASE` и `<имя 23>`; House по-прежнему `BASE` и `Corpus`.
2. Старая сцена Techno BASE и House Corpus звучат как раньше.
3. Рецепт 23: бочка 4/4, хэты/перкуссия меняются от `G` к `G` на MATERIAL; `G`, `Ctrl+Z`, `G` даёт другой дубль.
4. Нет сбоев и «заиканий» MIDI на плотных китах (R8), нет перезагрузок на сериях `G`.
5. Song TAKE на рецепте 23: соседние TAKE различаются по хэтам.
6. Само прослушивание T5.

## Точки остановки

- **SP0** — до T2: ответы на Q1–Q9, критерии в PLAN.md.
- **SP1** — после T2: сколько вариантов (ожидаемо один).
- **SP2** — после PC: GO → профиль; FAIL → линия стоит, вывод про `deep` пересматривается.
- **SP3** — после T3: профиль Techno (бочка, свинг) и проверка `min_event_vel`.
- **SP4** — после T4-A: priors Techno и блок заголовка.
- **SP5** — после T4-C: бас/лид 23 против BASE.
- **SP6** — после T4-E: FAIL → назад к T4-D.
- **SP7** — перед T5: прошивка — пользователь; «hardware accepted» — только с его подтверждения.

## Предлагаемые априорные значения Techno (допущение, не измерение; утверждает пользователь на SP4)

Обоснование: классический Techno 4/4 (Detroit/Berlin) — прямой (почти без свинга) грув; клэп на 2 и 4 есть не всегда; хэты плотнее, чем в House, часто 16-е с акцентами; открытый хэт или райд на слабой восьмой; ритм держит перкуссия. Лейна райда нет — его роль играет OH.

Снейр/клэп (роль `snare`):
| поле | значение | комментарий |
|---|---|---|
| protected | нет (маска 0) | клэп в Techno не обязателен |
| клетки (вес) | `0x1010` 4,12 (0,55); `0x1000` 12 (0,15); `0x0000` без клэпа (0,15); `0x9010` 4,12,15 (0,15) | гипнотичные дубли без клэпа |
| сбивка | нет (или 14,15 на 4-м такте — Q на SP4) | Techno чаще без сбивок |
| голос | клэп 0,70, клэп+снейр 0,20, снейр 0,10 | |

Хэты (колода из 5 китов — нечётная, факт 14):
| кит | CH | OH | вес | идея |
|---|---|---|---|---|
| T1 | `0xBBBB` | `0x4444` | 0,25 | 16-е + открытый на офбите |
| T2 | `0xFFFF` | — | 0,20 | ровные 16-е (роллинг) |
| T3 | — | `0x4444` | 0,20 | только офбит (минимал) |
| T4 | `0x5555` | — | 0,15 | ровные восьмые |
| T5 | `0xBFBF` | `0x4040` | 0,20 | плотные 16-е, открытый на 2-м и 4-м офбите |
(Окончательные маски проверяет codegen: CH и OH не на одном шаге. Громкость: CH на офбитах 95, прочие 55 — акцентная «качка» 16-х; OH 80.)

Перкуссия (если Q4 = да; лейн RM): клетки `0x0000` (0,30), `0x2492` 1,4,7,10,13 (0,25, «3-3-2»-подобная), `0x0808` 3,11 (0,25), `0x8888` 3,7,11,15 (0,20); громкость 70. На шагах 0/4/8/12 перкуссии нет.

Свинг — измеренный (`techno.base`), priors его не задают.

## Решения пользователя (SP0, 2026-12-08)

- **Q1:** докачать оставшиеся 30 архивов Jamendo (вместо рекомендованного «не докачивать»). Варианты `dub`/`industrial` остаются в конфиге; сколько вариантов идёт дальше — решается на SP1 по фактическим числам (< 30 — NO-GO, вручную не добираются).
- **Q2:** темп `[120, 150]` — принято.
- **Q3:** `rival_styles` из House и исключение треков `house.base` — принято.
- **Q4:** перкуссия как prior — да, только лейн RM.
- **Q5:** ADTOF не используется, детектор `bands` — принято.
- **Q6:** свинг S1 — принято.
- **Q7:** ABX House Corpus против Techno Corpus слепо, ≥ 12/16: только барабаны, 126 BPM, один кит SEQTRAK, свинг каждой стороны свой.
- **Q8:** предпочтение Techno Corpus против Techno BASE — **на слух** (как у House), не слепо.
- **Q9:** ID 23, имя `Corpus` — принято.
- **Q10:** при провале PC — решение на точке остановки SP2.

## Вопросы пользователю (SP0)

- **Q1. Один вариант.** Данные не дают detroit (нет ни тега, ни стиля Discogs), dub (~10) и industrial (~13, к тому же это индастриал, а не индастриал-техно). Принять сценарий «один вариант `techno.base`» заранее, оставив `dub`/`industrial` в конфиге только для записи NO-GO? *Рекомендация: да.* Докачивать оставшиеся 30 архивов ради подстилей не стоит: по оценке +22% кандидатов, до 30 не хватает.
- **Q2. Диапазон темпа Techno** для фильтра: `[120, 150]`? *Рекомендация: да* (коридор прошивки 124–146 с запасом; dub techno ниже 120 всё равно NO-GO).
- **Q3. Чистота корпуса для контроля:** соперники из House в `margin` (`rival_styles`) и исключение треков `house.base`? Это сокращает `techno.base` с ~154 до ~114 (до отсева по темпу), но без этого корпуса пересекаются. *Рекомендация: да.*
- **Q4. Перкуссия (лейн RM) как prior в Techno v1?** Без неё отличие Techno от House на барабанах при одном темпе — в основном клэп, плотность хэтов и свинг; ABX может не пройти. Цена: расширение `DrumPriors` (append-поле, у House 0), codegen и CONTRACT; метрика перкуссию не видит (эмиттер пишет только kick/snare/hat/ohat/bass). *Рекомендация: да, только RM, без томов.* Не проверено, на какой трек SEQTRAK уходит лейн RM.
- **Q5. ADTOF снова?** *Рекомендация: нет.* Он не прошёл критерии на синтетике (ложные хэты на бочке), а контроль должен сравнивать данные одного детектора; House посчитан на `bands`.
- **Q6. Свинг:** как у House — S1 (G свинг не меняет; в A/B каждая рука на своём измеренном свинге через FEEL) или S2 (G рецепта 23 ставит измеренный свинг, с Undo; правка поведения G и трёх файлов документации)? *Рекомендация: S1.*
- **Q7. Условия ABX House Corpus против Techno Corpus:** только барабаны (синты заглушены), один BPM 126, один барабанный кит SEQTRAK, свинг каждой руки — свой измеренный? Или полный микс, как звучит продукт (тогда ABX выигрывается на темпе/синтах и про генератор ничего не говорит)? *Рекомендация: только барабаны, 126 BPM, свой свинг.*
- **Q8. Предпочтение Techno Corpus против Techno BASE:** слепо ≥ 9/12 или приёмка на слух, как у House? *Рекомендация: слепо* — сессия ABX уже настроена, это +20 минут, а у House слепой тест так и не проводился ни разу.
- **Q9. ID и имя:** новый ID 23 с именем `Corpus` (в строке RECIPE Techno), или иное имя (`Lab`, `Measured`)? Расширять смысл ID 22 на все режимы не рекомендую: 22 закреплён тестами как House-only. *Рекомендация: 23, имя `Corpus`.*
- **Q10. Если PC провалится:** что из (а)/(б)/(в) в этапе PC предпочтительнее заранее? Можно не отвечать сейчас — линия всё равно остановится на SP2.

## НЕ ПРОВЕРЕНО (на момент плана)

- Числа корпуса — оценка по top-5 стилей из `styles.jsonl` House-прогона; точные будут после `styles_techno.jsonl`. Доля отсева по темпу у Techno — по аналогии с House.
- Как `bands` и beat_this ведут себя на техно 130–150 BPM и на перегруженной бочке; сохранится ли защита бочки 0/4/8/12 с `min_event_vel 0.5`.
- Текущие diversity/protected Techno BASE на HEAD (последний замер на старой сборке: GENRE 1/8; аудит — 4/4 только в 50% тактов).
- Что G на MATERIAL для Techno доходит до `GenreIdiom::apply` с ненулевым `drums` (по коду — да, как у House 22; прогоном для Techno не проверено).
- Совпадение баса/лида рецепта 23 и BASE (SP5).
- Что `Unsupported` гармонии у рецепта 23 ведёт себя так же, как у BASE во всех путях (по коду — тот же статус).
- Нет ли тестов или UI, требующих уникальных имён рецептов (`Corpus` дважды).
- На какой трек SEQTRAK идёт лейн RM; доходит ли свинг сцены до MIDI-выхода SEQTRAK.
- `sizeof(VariantProfile)` после расширения `DrumPriors`, размещение во flash на xtensa.
- Влияние общих артистов на PC (только чувствительностью, после прогона).

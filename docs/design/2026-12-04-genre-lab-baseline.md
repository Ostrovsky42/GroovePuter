# Genre lab: baseline текущей генерации (House / Techno / UK Garage / Acid BASE)

Контракт PR-3 (`scripts/genre-lab/docs/AGENT_TASKS.md`): записанный, воспроизводимый замер
текущих BASE. Код генерации не менялся; этот PR добавляет только этот файл.

- Дата замера: 2026-12-04.
- SHA сборки (`build_sha` в каждой строке JSONL): `861d1870` (merge #512, `origin/main`).
- **Только host.** Сборка SDL2-эмулятора (`tools/gen_probe/build.sh`) на Linux. С устройством не сверялось (НЕ ПРОВЕРЕНО, см. «Что не сделано»).
- Рецепт 0 каждого режима (BASE), P3 (умолчание устройства, `src/state/generation_request_state.h:19-21`), 8 дублей на режим.

## Как воспроизвести

```bash
bash tools/gen_probe/build.sh tools/gen_probe/genrefeatures.cpp "$W/gf"
# ВАЖНО: путь к --emit-takes-jsonl только абсолютный. Относительный путь файл не создаёт и не сообщает об ошибке.
for m in house techno ukgarage acid; do
  # MATERIAL G, 4 такта, k-й дубль = k-е нажатие G на пустом Song (clear == undo)
  "$W/gf" --emit-takes-jsonl "$W/m_$m.jsonl" --mode $m --recipes 0 --takes 8 \
      --phrase-bars 4 --p-level p3 --pattern-address 0xFFFF --sequence clear
  # GENRE G, 1 такт, адрес устройства 0
  "$W/gf" --emit-takes-jsonl "$W/g_$m.jsonl" --mode $m --recipes 0 --takes 8 \
      --g-path genre --g-address 0
done
cd scripts/genre-lab
PYTHONPATH=src python3 -m gplab diversity --takes "$W/m_house.jsonl"                       # все роли
PYTHONPATH=src python3 -m gplab diversity --takes "$W/m_house.jsonl" --roles kick,snare,bass
PYTHONPATH=src python3 -m gplab diversity --takes "$W/m_house.jsonl" --roles bass
# сетки (раздел 4):
"$W/gf" --emit-takes-jsonl "$W/pm.jsonl" --mode house --recipes 0 --takes 2 --phrase-bars 4 \
    --p-level p3 --pattern-address 0xFFFF --sequence clear --print-grid
"$W/gf" --emit-takes-jsonl "$W/pg.jsonl" --mode house --recipes 0 --takes 2 --g-path genre --g-address 0 --print-grid
```

Что измеряется: метрики `gplab` смотрят **позиции шагов** (взвешенные хэмминги масок), высота нот
в них не участвует. Мелодия (Synth B) не измеряется вообще (issue #516). Роли: kick=BD, snare=SD+CP,
hat=CH, ohat=OH, bass=Synth A (`scripts/genre-lab/docs/CONTRACT.md`).

## 1. Два пути G — разные объекты

| | MATERIAL G | GENRE G |
|---|---|---|
| Вход в коде | `phrase_page.cpp:1215-1216` → `generatePhraseToSong` `:1480` | `genre_page.cpp:421-436` → `applyCurrent(true)` `:347` |
| Что создаёт | фраза 4 такта, дописывается в Song | 1 такт в текущий слот |
| Ключ таблицы попыток | 0xFFFF (`kLogicalPhraseAttemptChannel`) | адрес паттерна (на свежей загрузке 0) |
| Дублей в таблице ниже | 8 фраз по 4 такта | 8 тактов |

Для k=0 оба пути дают одинаковый первый такт (проверяется в `test_takes_jsonl.sh`, PASS 10; сетки в разделе 4 это показывают).

## 2. Diversity: distinct/8 и mean_pair_hits (P3, `tau` по умолчанию)

### MATERIAL G (4 такта, 8 дублей)

| режим | distinct/8 все роли | distinct/8 kick+snare+bass | bass distinct/8 | mean_pair_hits kick | snare | hat | ohat | bass |
|---|---|---|---|---|---|---|---|---|
| house | 7 | 4 | 2 | 1.143 | 0.000 | 4.036 | 2.214 | 3.973 |
| techno | 4 | 3 | 1 | 3.652 | 0.000 | 4.446 | 3.000 | 0.107 |
| ukgarage | 5 | 4 | 1 | 2.866 | 0.000 | 1.045 | 2.911 | 0.536 |
| acid | 2 | 2 | 1 | 0.250 | 0.000 | 0.000 | 1.000 | 0.429 |

### GENRE G (1 такт, 8 дублей)

| режим | distinct/8 все роли | distinct/8 kick+snare+bass | bass distinct/8 | mean_pair_hits kick | snare | hat | ohat | bass |
|---|---|---|---|---|---|---|---|---|
| house | 6 | 2 | 2 | 0.000 | 0.000 | 2.000 | 0.679 | 4.000 |
| techno | 1 | 1 | 1 | 0 | 0 | 0 | 0 | 0 |
| ukgarage | 1 | 1 | 1 | 0 | 0 | 0 | 0 | 0 |
| acid | 2 | 2 | 2 | 0 | 0 | 0 | 0 | 2.000 |

Снейр не меняется ни в одном режиме и ни на одном пути (mean_pair_hits snare = 0 везде).
GENRE G у Techno и UKG даёт **одинаковые позиции шагов во всех 8 дублях**; меняются только высоты
баса (см. раздел 3), а метрика высоту не видит. Это ожидаемое поведение метрики, а не вывод «генерация
не меняется».

## 3. Периодичность баса (k против k+2) и точное число различных басов

Сравнение точное (без `tau`): «ритм» — множество шагов баса, «ритм+высота» — шаги и MIDI-ноты.
Колонка «k==k+2» — сколько пар из 6 (k=0..5) совпало.

| путь | режим | ритм k==k+2 | ритм+высота k==k+2 | различных ритмов | различных ритм+высота |
|---|---|---|---|---|---|
| MATERIAL | house | 5/6 | 3/6 | 3/8 | 5/8 |
| MATERIAL | techno | 2/6 | 0/6 | 2/8 | 4/8 |
| MATERIAL | ukgarage | 2/6 | 1/6 | 2/8 | 4/8 |
| MATERIAL | acid | 5/6 | 1/6 | 2/8 | 5/8 |
| GENRE | house | 6/6 | 3/6 | 2/8 | 4/8 |
| GENRE | techno | 6/6 | 1/6 | 1/8 | 3/8 |
| GENRE | ukgarage | 6/6 | 1/6 | 1/8 | 4/8 |
| GENRE | acid | 4/6 | 2/6 | 2/8 | 4/8 |

(Различных ритмов у MATERIAL house = 3 точно, а `gplab` даёт bass distinct 2/8: `gplab` склеивает дубли,
расстояние которых меньше `tau`. Оба числа верны для своего определения.)

**House, GENRE G:** ритм баса имеет период 2 (6/6), т.е. два ритма; высоты дают ещё варианты (3/6 при
k против k+2). Итого: «два ритмических шаблона, три-четыре варианта высот, а не 8 разных идей».

### Бас-диагональ House

Аудит 2026-11-10 (`docs/design/2026-11-10-genre-usability-audit.md`, база `ec0c8e25`) фиксировал для
баса House 0.0, сейчас mean_pair_hits bass = 3.973 (MATERIAL) / 4.000 (GENRE).

- Установлено чтением: House выбирает идиому по чётности попытки, `variantFor(...)` в
  `src/generation/idiom/genre_idiom.h:181-183` (`press & 1` → `k_house_organ_stab` / `k_house_piano_bass`).
  Два варианта добавлены коммитами `55203f74` и `49db976d` (оба 2026-11-12), то есть после базы аудита.
- Совпадает с периодом 2 у ритма баса (таблица выше).
- **НЕ ПРОВЕРЕНО:** что именно эти коммиты породили разницу 0.0 → 4.0. Прямого прогона `ec0c8e25` тем же
  эмиттером нет (эмиттера на тот момент не существовало). Это гипотеза, согласованная с чтением кода.
- P2 и P3 дают одинаковый результат: idiom.level = P1?0:1, а Calm→2, Lively→1 (`strong_rhythm_migration.cpp:1282-1285`), P2=P3.
  UKG выбирает вариант по `salt & 1` (`genre_idiom.h:190`). Подробности — issue #517.

## 4. Сетки House BASE, k=0 и k=1

Сырой вывод `--print-grid` (60 строк): GENRE (1 такт на дубль), затем MATERIAL (4 такта на дубль;
нумерация тактов с 1). Шаги 0–15, `x` — удар, у баса — нота и `~` — продолжение.

```text
== GENRE house.base take 0 bar 1
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  x  .  x  . | .  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  x  . | .  .  .  . | .  .  .  . 
BASS C 2 ~  . C 2| . C 2C 3 . |C 2 ~ D#2 . | . C 2G 1 . 
== GENRE house.base take 1 bar 1
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  .  .  x  . | .  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  x  . | .  .  .  . | .  .  x  . 
BASS C 3 ~  .  . |C 3 ~  .  . |C 3 ~  .  . |A 2 ~ G 2 . 
== MATERIAL house.base take 0 bar 1
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  x  .  x  . | .  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  x  . | .  .  .  . | .  .  .  . 
BASS C 2 ~  . C 2| . C 2C 3 . |C 2 ~ D#2 . | . C 2G 1 . 
== MATERIAL house.base take 0 bar 2
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  x  .  x  . | .  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  x  . | .  .  .  . | .  .  .  . 
BASS C 2 ~  . C 2| . C 2C 3 . |C 2 ~ D#2 . | . C 2G 1 . 
== MATERIAL house.base take 0 bar 3
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  x  .  x  . | .  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  x  . | .  .  .  . | .  .  .  . 
BASS C 2 ~  . C 2| . C 2C 3 . |C 2 ~ D#2 . | . C 2G 1 . 
== MATERIAL house.base take 0 bar 4
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  x  .  x  . | .  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  x  . | .  .  .  . | .  .  .  . 
BASS C 2 ~  . C 2| . C 2C 3 . |C 2 ~ D#2 . |C 2 ~ C 3 . 
== MATERIAL house.base take 1 bar 1
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  .  .  x  . | x  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  .  . | .  .  .  . | .  .  x  . 
BASS C 2 ~  .  . |C 2 ~  .  . |C 2 ~  .  . |A 1 ~ G 1 . 
== MATERIAL house.base take 1 bar 2
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  .  .  x  . | x  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  .  . | .  .  .  . | .  .  x  . 
BASS C 3 ~  .  . |C 3 ~  .  . |C 3 ~  .  . |A 2 ~ G 2 . 
== MATERIAL house.base take 1 bar 3
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  .  .  x  . | x  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  .  . | .  .  .  . | .  .  x  . 
BASS C 2 ~  .  . |C 2 ~  .  . |C 2 ~  .  . |A 1 ~ G 1 . 
== MATERIAL house.base take 1 bar 4
KICK  x  .  .  . | x  .  x  . | x  .  .  . | x  .  x  . 
SNRE  .  .  .  . | x  .  .  . | .  .  .  . | x  .  .  . 
HATC  .  .  x  . | x  .  x  . | x  .  x  . | x  .  x  . 
OHAT  .  .  .  . | .  .  .  . | .  .  .  . | .  .  x  . 
BASS C 2 ~  .  . |C 2 ~  .  . |C 2 ~  .  . | .  . A#1 ~ 
```

Видно: снейр во всех тактах одинаков; бочка не меняется между k=0 и k=1; различаются хет, открытый хет и
бас. На k=1 бас GENRE стоит на `C 3` / `A 2 G 2`, а бас MATERIAL — на `C 2` / `A 1 G 1` (у MATERIAL к тому же
на последнем такте высоты разные). Причину различия октав не исследовал (НЕ ПРОВЕРЕНО); k=0 у двух путей совпадает.

## Связанные issues

- #509 — DRUM AUTOMATION: groove swing/humanize не доходит до звука; микротайминг в этом baseline не измерен (`timing:"grid"`).
- #513 — MATERIAL G даёт два дубля, затем NO ROOM, MAKE ROOM не освобождает такты Song.
- #515 — решение о заморозке лида (Synth B) в PR-4. #516 — метрики роли lead. #517 — находки по идиомам (UKG по salt, P2=P3).

## Что сделано / как проверено / что НЕ сделано

**Сделано:** замер 4 BASE × 2 пути G × 8 дублей, таблицы по ролям, периодичность баса, сетки House,
команды и SHA. Только документ; код генерации, recipe/variant ID и golden-корпус не тронуты.

**Проверено:** собрано и прогнано локально на `861d1870`; числа из таблиц получены командами выше.
Сетки k=0 у двух путей совпадают (согласуется с PASS 10 `test_takes_jsonl.sh`).

**НЕ сделано / НЕ ПРОВЕРЕНО:**
- Сверка с устройством по k=0 и k=1 (3c) — нужна ваша проверка на железе. Все числа host-only.
- Микротайминг (swing, `steps[s].timing`) — DEFERRED, grid-режим.
- Мелодия (Synth B) не измеряется; профили из реального корпуса ещё не построены, `validate` против них не запускался.
- Причина бас-диагонали House (0.0 → 4.0) не подтверждена прямым прогоном `ec0c8e25`.
- Цифры памяти ADV/SEQTRAK не снимались (прошивочные пути не менялись).

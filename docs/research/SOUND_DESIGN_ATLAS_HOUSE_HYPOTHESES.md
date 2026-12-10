# Sound Design Atlas: внешние гипотезы для семейства House

**Статус:** исследовательский реестр, **не** утверждённые runtime-рецепты.  
**Проверено по страницам сайта:** 2026-11-29.  
**Область:** GroovePuter GENRE G, семейство House, внешнее MIDI-устройство Yamaha SEQTRAK.  
**Изменения генератора / идентификаторов / весов:** отсутствуют.

## 1. Что это за источник

- Каталог: https://ableton.onefootstep.us/genres/
- Название сайта: *Ableton 12 Sound Design Atlas*.
- Это внешний независимый справочник по техникам музыкального производства, **не** официальный API или нормативный источник Ableton, **не** аудиодатасет с размеченными MIDI.
- Ниже пересказаны отдельные музыкальные гипотезы, а не перенесены авторские Ableton-патчи, пресеты или тексты.
- Сайт изменяемый. Дата просмотра указана выше; версия конкретных страниц и неизменяемый контент-хеш **не зафиксированы**.
- Лицензия на перераспространение материалов сайта здесь **не подтверждена**: не копировать страницы, картинки, аудио, патчи или готовые наборы данных в репозиторий без отдельной проверки прав.
- Числовые диапазоны с сайта — **редакторские ориентиры**, не эмпирические оценки распределений по корпусу.

**Важно: не путать источники с одинаковым словом Atlas.**

- `SEQTRAK Pattern Atlas v2.6` в [Atlas Vocabulary Extraction](../architecture/ATLAS_VOCABULARY_EXTRACTION.md) — ранее исследованный проектный архив с отдельным evidence/provenance contract.
- `Ableton 12 Sound Design Atlas` — **внешний качественный справочник**. Он не расширяет автоматически корпус SEQTRAK Pattern Atlas, не изменяет измеренные частоты и не получает статус `PROJECT_OWNED_EXACT`.

Использовать существующий классификатор доказательств из
[Atlas Pass #1 Evidence basis](../architecture/ATLAS_PASS1_EVIDENCE_BASIS.md):
все утверждения, извлечённые из этого справочника, относятся к **`EDITORIAL_CURATED`**.
Статус проверки каждого утверждения задаётся отдельно: `UNTESTED`, `MEASURED`,
`REJECTED` или `INSUFFICIENT`. Сам факт наличия числа в статье не делает его `MEASURED`.

## 2. Реестр страниц и границы интерпретации

| Источник | Тип страницы | Что может дать | Чего не доказывает |
|---|---|---|---|
| [Genres index](https://ableton.onefootstep.us/genres/) | каталог | Какие стили автор рассматривает раздельно | Полноту жанровой таксономии |
| [Deep House](https://ableton.onefootstep.us/genres/deep-house.html) | жанровое руководство | Бас, гармония, swing, роль тембров | Частоты событий в реальном корпусе |
| [Minimal House](https://ableton.onefootstep.us/genres/minimal-house.html) | жанровое руководство | Отрицательное пространство, offbeat sub, перкуссия | Статистическую универсальность паттернов |
| [Tech House](https://ableton.onefootstep.us/genres/tech-house.html) | соседний стиль | Контрольная альтернатива для House | Необходимость добавлять отдельный VARIANT |
| [Acid / 303](https://ableton.onefootstep.us/sounds/acid-303.html) | sound-design руководство | Monophonic line, accent, slide, фильтр | Готовую спецификацию жанра Acid House |
| [Famous Acid House & Acid Techno Records](https://ableton.onefootstep.us/deconstructions/famous-acid-tracks.html) | разбор записей | Отдельные проверяемые композиционные приёмы | Независимый MIDI-ground-truth или единый эталон поджанра |
| [Deep House Track Deconstruction](https://ableton.onefootstep.us/deconstructions/deep-house-track.html) | разбор построения | Идеи развития и инструментальных ролей | Измеренный закон вариативности |

На дату просмотра в каталоге **нет отдельных жанровых страниц** для `Acid House` и
`Chicago House`. Не создавать искусственные URL и не записывать их в реестр как
просмотренные страницы.

## 3. Сравнительная гипотеза: House BASE / Deep / Minimal / Acid

Это **кандидаты исследовательской классификации**, а не подтверждённая схема UI
и не резервирование новых `GenreRecipeId`. Существующие ID и golden оставлять без изменений.

| Профиль | Предварительная музыкальная идентичность | Проверяемая композиционная гипотеза | Акустическая гипотеза для SEQTRAK |
|---|---|---|---|
| **House BASE** | Существующий контракт движка, не «усреднение» внешнего Atlas | Сохраняются текущие genre anchors, baseline rhythm / harmony и legacy golden | Фиксированный контрольный пресет |
| **Deep House** | Тёплый 4/4, движущийся бас, развёрнутая аккордовая гармония | Двухтактовые басовые контуры; чаще аккорды с 7-й/9-й; hats допускают swing; сравнить степень независимости баса от kick | Более мягкие атаки, округлый бас, Rhodes/organ-like timbre, умеренное пространство |
| **Minimal House** | Короткий kick, offbeat sub, редкие хуки, высокая роль микро-перкуссии | Больше пустот в мотиве и гармонии; бас тяготеет к offbeat; разнообразие hats/perc выше, чем lead; проверять совместный kick–bass, а не независимые P(onset) | Короткие хвосты kick, сухой центр, детальная перкуссия |
| **Acid House** | House-каркас плюс выразительная монофоническая acid-линия | 16-step bass/melody phrase с вариациями pitch, accent и legato; измерять повторность/изменения фразы, а не только количество нот | Фильтр/резонанс/акцент/слайд **только при подтверждённой поддержке конкретного SEQTRAK sound/CC** |

Редакторские BPM-коридоры страниц: Deep `118–125`, Minimal `122–128`,
Tech House `125–130`. Они не являются автоматическими ограничениями движка
без проверки корпусом, существующим `GenerationProfile` и пользовательским
правилом применения tempo. Для Acid House нет отдельного BPM-коридора,
подтверждённого профильной страницей жанра.

### Соседние стили и ложные различия

- **Tech House** использовать в пилоте как *negative/neighbor comparator*: важны
  отношения kick/sub и перкуссионный rolling groove. Пока не создавать ещё один
  House VARIANT только потому, что на сайте есть отдельная страница.
- **Chicago House / Chicago Jack** — исторически и в проектной таксономии
  отдельный случай. Не переименовывать существующие рецепты и не выводить
  его параметры из отсутствующей страницы Chicago House.
- **Acid House** не сводить к смене тембра: нужны различимые MIDI-контуры и
  вариативность accent/slide. Обратное тоже верно: 303-like MIDI без подходящего
  синтезатора не гарантирует убедительное acid-звучание.

## 4. Реестр проверяемых утверждений

Каждая строка ниже имеет источник `EDITORIAL_CURATED` и начальный статус
`UNTESTED`; числовые критерии **не подгонять** под текущий генератор.

| ID | Гипотеза | Признак / измерение | Контроль и способ опровержения |
|---|---|---|---|
| H-BASE-01 | GENRE G не ломает историческую BASE-идентичность | golden trace, protected onsets, default P3 | Побитовое сравнение старых рецептов, hardware `k=0,1` |
| H-DEEP-01 | Deep чаще использует развивающийся двухтактовый бас | bass phrase repeat/variation over 2 bars, onset/pitch contour | Holdout-распределение против BASE/Minimal |
| H-DEEP-02 | Deep использует более насыщенную гармонию | доля 7th/9th chord structures, chord attack density | MIDI-экстрактор; наличие синтезатора не считается доказательством |
| H-DEEP-03 | Deep сохраняет straight kick и допускает swung secondary roles | timing by role, confidence/correction for onset detector latency | Audio/MIDI alignment; оценивать только после снятия DEFERRED timing |
| H-MIN-01 | Minimal отличается осмысленной разреженностью | rest ratio, lead/chord density, phrase event entropy | Сравнить с Deep/BASE на совпадающих P, длине и BPM |
| H-MIN-02 | Minimal sub чаще отвечает kick между долями | conditional kick–bass lag/overlap, offbeat onset rate | Совместные события, не независимые 16-step marginals |
| H-MIN-03 | Minimal разнообразится перкуссией, не разрушая skeleton | role-separated distinct(8), protected-step invariants | Сравнить `k` и `k+2`, учитывать повтор ABAB |
| H-ACID-01 | Acid-линия имеет собственный распознаваемый pitch/accent контур | intervals, repeated motifs, accent positions, rests | Сравнить с BASE при фиксированном звуке |
| H-ACID-02 | Slides/legato добавляют выразительность только при реальном MIDI support | overlap/CC trace, recorded SEQTRAK output | При отсутствии доказанной поддержки: `INSUFFICIENT`, не PASS |
| H-NEIGHBOR-01 | Соседние варианты статистически различимы по структуре | holdout-calibrated pairwise distances; role slices | Negative-control Tech House, слепые проверки после калибровки |

## 5. Процедура проверки и критерии остановки

1. **Baseline сначала:** `GENRE G`, `House BASE`, `P3`, аппаратная сверка
   `k=0` и `k=1`. Не смешивать с `MATERIAL G`; измерять `k=0..7`,
   `bass-only distinct`, `k vs k+2`, protected-step invariants.
2. **Сначала selfcheck ML-конвейера:** модели beat/downbeat/stems/transcription
   не считать проверенными только по существованию адаптеров. Записать метрики
   ошибок на эталонных аудио+MIDI и разрешения на данные.
3. **Корпус:** MTG-Jamendo author tags и Discogs400 дают *отдельные сигналы*,
   не два независимых ground-truth. Отбор по исполнителям, confidence margin и
   правам. Вариант помечать `INSUFFICIENT`, если после отбора осталось
   недостаточно независимых треков (ориентир пилота — >=30, не факт наличия).
4. **Одна схема признаков:** корпус и host-emitted GENRE G JSONL проходят через
   идентичный **структурный** feature extractor. Сохранять роли, совместные
   события, phrase context, quality flags; не переводить сомнительные
   транскрипции в «точные» protected steps.
5. **Holdout:** пороги fidelity/accuracy/diversity/identity/protected калибровать
   **до** оценки новых рецептов на музыкальном holdout, отделённом по артистам.
   Изменение порогов — отдельное ревью и отдельный коммит.
6. **Не путать типы тестов:**
   - Composition: одинаковые SEQTRAK sounds, разные MIDI/generation;
   - Full genre: variant-specific SEQTRAK preset, отдельная аудио-оценка;
   - Discogs400 принимает **аудио**, не беззвучные MIDI или JSONL.
7. **Готовность к внедрению:** только после проверки реального корпуса,
   calibration report и аппаратного прослушивания на SEQTRAK. Результаты
   `host-only` не считать результатами устройства.
8. **Compatibility:** append-only recipe IDs лишь после выбора семантики и
   проверки; старые golden остаются неизменными. Не возрождать удалённый
   MORPH, TEXTURE page или второй путь reroll.

Входная точка запланированного офлайн-конвейера:
`scripts/genre-lab/` — **PR #507** (на дату проверки PR не слит в `main`);
отсутствие этой папки в `main` не считается ошибкой данного документа.

## 6. Решение об интеграции

**Сейчас:** принять как `EDITORIAL_CURATED / UNTESTED` в документацию.  
**Позднее:** признать конкретные гипотезы `MEASURED` только с SHA входных
данных, воспроизводимой командой, результатами на holdout и отчётом
о методике.  
**Не делать сейчас:** изменять runtime-веса, генерировать «подтверждённые»
C++-профили из этих описаний, объявлять CI-гейт настроенным либо
заявлять, что звук SEQTRAK уже проверен.

Связанные документы:

- [Четырёхосевые жанровые профили](./GROOVE_MODEL_GENRE_PROFILES.md)
- [Atlas Vocabulary Extraction](../architecture/ATLAS_VOCABULARY_EXTRACTION.md)
- [Atlas Pass #1 Evidence basis](../architecture/ATLAS_PASS1_EVIDENCE_BASIS.md)
- [Genre usability audit 2026-11-10](../design/2026-11-10-genre-usability-audit.md) — **исторический документ, его числовой baseline не переиспользовать**.

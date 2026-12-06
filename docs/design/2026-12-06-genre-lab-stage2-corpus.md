# Genre lab, этап 2: корпус пилота House (base / deep / acid)

Контракт этапа 2 (`scripts/genre-lab/docs/PLAN.md`): теги → кандидаты → стили → отбор. **GO:** ≥ 2 варианта набрали ≥ 30 треков. Код генерации не менялся.

**Вердикт: GO по `house.base` (133) и `house.deep` (33). `house.acid` — NO-GO (2), откладывается.**

| вариант | подходит | выбрано | артистов | статус |
|---|---|---|---|---|
| house.base | 133 | 133 | 93 | GO |
| house.deep | 33 | 33 | 27 | GO (запас над порогом 30 небольшой) |
| house.acid | 2 | 2 | 2 | NO-GO |

Отброшено по правилу меток (тег автора И Discogs-400 со стилем впереди соседей на `min_margin`): 678 из 846 кандидатов в выборке.

## Условия

- Метаданные: MTG-Jamendo `autotagging_genre.tsv` (скачан с GitHub MTG/mtg-jamendo-dataset, в git не входит).
- Аудио: `raw_30s/audio-low` (mono, mp3 VBR), **только 45 архивов из 100** и только кандидаты (846 треков, 2,95 ГиБ, 3,8 ГиБ на диске вместе с ранее скачанными). Не весь корпус.
- Выбор архивов: seed 42. Первые 20 — `random.sample`; ещё 25 — из оставшихся, сид `seed+1`. Список: `00 01 03 04 07 11 13 14 17 21 22 27 28 29 30 31 35 37 39 40 41 46 51 53 54 57 64 67 69 71 75 77 78 79 81 84 85 86 87 89 90 91 93 94 96`. Архивы выбирались не по жанру.
- Кандидаты: теги `house` / `deephouse` / `techno` (`pilot_house.yaml`, правка `house.acid` в #519), длительность ≥ 90 с, не более 3 треков на артиста.
- Классификатор: Essentia Discogs-400 (effnet), окно до 60 с от 20% длины трека, CPU. `min_style_prob 0.25`, `min_margin 0.05`, без изменений порогов после прогона.
- Окружение: Python 3.10, `essentia-tensorflow 2.1-beta6-dev`.

## Как воспроизвести

```bash
cd scripts/genre-lab
python3 -m venv data/venv-ml && data/venv-ml/bin/pip install essentia-tensorflow numpy pyyaml
bash scripts/fetch_models.sh data/models
curl -fsSL -o data/jamendo/autotagging_genre.tsv \
  https://raw.githubusercontent.com/MTG/mtg-jamendo-dataset/master/data/autotagging_genre.tsv
PYTHONPATH=src python3 -m gplab selfcheck --config config/pilot_house.yaml --models data/models
# сначала 20 архивов, затем расширение до 45 (кеш индексов tar в data/audio/tar_index сохраняет выбор)
data/venv-ml/bin/python scripts/fetch_subset.py --tsv data/jamendo/autotagging_genre.tsv \
  --config config/pilot_house.yaml --out data/audio --tars 20 --budget-gb 3.5
data/venv-ml/bin/python scripts/fetch_subset.py ... --tars 45 --budget-gb 6
PYTHONPATH=src data/venv-ml/bin/python -m gplab styles --candidates data/audio/subset_candidates.csv \
  --audio-root data/audio --models data/models --config config/pilot_house.yaml --out data/audio/styles.jsonl
PYTHONPATH=src python3 -m gplab select --candidates data/audio/subset_candidates.csv \
  --styles data/audio/styles.jsonl --config config/pilot_house.yaml --out out/corpus
```

Повтор «с нуля» на 45 архивов даст другой набор, чем шаг 20 → 45 (разный алгоритм `random.sample`): воспроизводимость обеспечивает список архивов выше, а не одна команда. Результат отбора (`manifest.csv`, `selection_report.json`) лежит рядом с этим файлом; в manifest только идентификаторы треков и метрики, без аудио.

## Что показал классификатор

- `house.deep`: Deep House ≥ 0,25 у 55 из 550 треков первой выборки, но тег `deephouse` и стиль совпадали лишь у 10 из 43 помеченных `deephouse` (остальных классификатор отнёс к House, Techno, Tech House). Метки авторов Jamendo и Discogs расходятся, и политика `both` отбирает только согласованные треки.
- `house.acid`: максимум 0,435; ≥ 0,25 у 2 из 550. Такого материала в Jamendo с этой разметкой почти нет. По плану NO-GO-вариант откладывается, а не добирается вручную.

## Что сделано / как проверено / что НЕ сделано

**Сделано:** индексация tar-архивов по HTTP Range, скачивание выбранных mp3, классификация, отбор. Новый скрипт `scripts/genre-lab/scripts/fetch_subset.py`. Аудио не коммитится.

**Проверено:** `selfcheck` (три стиля найдены в модели), `select` дал отчёт выше. Файлы читаются как mp3 (`file`), частичных загрузок нет.

**НЕ сделано / НЕ ПРОВЕРЕНО:**
- `fetch_subset.py` не покрыт тестами (сетевой скрипт, проверен одним прогоном).
- Метки классификатора не проверялись на слух. Корпус по Jamendo не отражает клубные каталоги House; пригодность для профиля покажет этап 3 (ревью `profiles.json` глазами).
- `house.deep` с 33 треками на грани порога; калибровка (`holdout`) может дать NO-GO по варианту.
- `house.acid` отложен. Состав пилота: base + deep.
- Лицензия: MTG-Jamendo и модели Discogs-400 — только некоммерческое исследовательское использование. В репозиторий идут лишь агрегированные профили.
- Этап 3 не начат (нужны `demucs`, `basic-pitch`, `beat_this`, ADTOF).

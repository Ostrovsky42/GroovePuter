# Genre-lab: `Corpus` из таблиц для Lo-Fi (рецепт 37)

Дата: 2026-12-09. Метод Techno 23 и рецептов 24–28 (`2026-12-09-genre-lab-five-genres-priors.md`): барабаны из таблиц знаний о жанре (lo-fi hip hop, ленивый boom bap), бас и Synth B как у Lo-Fi BASE (`k_lofi_classic_chill`). Ничего не измерено по корпусу. Таблицы утвердил пользователь 2026-12-09.

## Что было у BASE

Lo-Fi BASE (маршрут Stage 7) берёт барабаны из словаря архетипов `kLoFiBase`: HalftimeSwitch 135 (снейр только на UI 9), SparseFastBreak 115 (брейк в духе DnB), FunkHouseBridge 95, ElectroGapPush 65, HypnoticSparse 55 (четыре в пол). Boom bap среди них не основной; хэты редкие. Рецепты 12–15 (Classic Chill, Drunken Groove, Lo-Fi House, Minimal Sleep) не меняются.

## Подключение

| Что | Где | Этап |
|---|---|---|
| таблицы и `applyRecipe37Drums(const Request&, DrumPatternSet&)` | `src/generation/idiom/genre_lab_recipe37_drums.h`, namespace `GenreIdiom::genre_lab::r37` | 2a |
| юнит-тест, source-гейт | `tests/test_genre_lab_lofi_drums.cpp`, `tests/test_genre_lab_lofi_drums_source.py` | 2a |
| константа, строка каталога, профиль, маршрут Stage 7, гармония BASE, `generationSeedRecipe`, `variantFor` → `k_lofi_classic_chill` | каркас `agent/20261209-genre-lab-corpus-scaffold-29-37` (ce726a51), влит merge | каркас |
| вызов `if (request.generativeMode == 15 && request.recipe == 37 && drums != nullptr)` после строки рецепта 28 в `GenreIdiom::apply`, include в конец `genre_idiom.h`, блок в `run_host_tests.sh` после Darksynth 28 | `genre_idiom.h`, `tests/run_host_tests.sh` | 2b |

Имена файлов, функций и namespace без названия жанра (`test_generation_orthogonality_source_regressions.py`).

## Таблицы

Шаги UI 1..16; маска — бит i = UI i+1.

| Партия | Варианты |
|---|---|
| Бочка (защищены UI 1, 11 = 0x0401, под басом BASE на 1 и 11) | 1·11 `0x0401` 35 (канон) · 1·8·11 `0x0481` 20 · 1·10·11 `0x0601` 15 · 1·11·14 `0x2401` 15 · 1·3·11 `0x0405` 15 |
| Снейр (защищены UI 5, 13 = 0x1010; остальное — призраки) | 5·13 `0x1010` 40 · +7 `0x1050` 15 · +15 `0x5010` 15 · +12 `0x1810` 15 · +2·16 `0x9012` 15 |
| Голос бэкбита | снейр 65 · снейр+клэп 25 · клэп 10; призраки всегда снейр |
| Хэты (колода {3,1,4,2,0}) | L1 восьмые `C 0x5555` (канон P1 NORMAL) · L2 16-е без «a» + открытый 16 `C 0x7777 / O 0x8000` · L3 офбит-восьмые `C 0x4444` · L4 восьмые + открытые 7·15 `C 0x1515 / O 0x4040` · L5 тихий шейкер мимо долей `C 0xEEEE` |
| Перкуссия (RM) | нет 40 · 4·12 `0x0808` 25 · 7·15 `0x4040` 20 · 6·9·12 `0x0920` 15; на шагах снейра (бэкбит, призрак, подхват) не ставится |
| Подхват | последний такт 4-тактовой фразы, не CALM: тихий снейр UI 15·16 (vel 48, 64), хэты на этих шагах молчат |

Велосити: бочка 110 (защищённая, акцент) / 92; бэкбит 104; призрак 42; CH восьмая 72 / прочая 46 / шейкер 38; OH 62; RM 54.

Уровни: P1 NORMAL — канон (1·11, 5·13, L1, без перкуссии; подхват остаётся). CALM — простые бочка и бэкбит, хэты по колоде, без перкуссии и подхвата. LIVELY — перкуссия всегда (кроме случая, когда все её шаги заняты снейром: 7·15 при призраке на 7 в такте с подхватом).

static_assert: суммы весов 100; каждая клетка бочки держит 1·11, снейра — 5·13; призраки, бэкбит и подхват не попадают на шаги бочки; перкуссия не попадает на шаги бочки; closed и open не пересекаются; колода нечётная.

## Решения

- Тайминг: вариант C — `timing = 0`, как у 22–28. LAID BACK / PUSH-PULL на Corpus-барабаны — отдельная задача сразу для всех жанров. Свинг сцены применяется при воспроизведении как обычно.
- Подхват UI 15·16 оставлен.
- Перкуссия пропускается на шагах снейра.

## Замер (gen_probe, genrefeatures; база ce726a51, голова — эта ветка)

Эмиттер выводит только бочку, снейр, хэты и бас: клэп и перкуссия в счёт не входят, разнообразие занижено. MATERIAL: P3, фраза 4 такта, 16 дублей (64 такта); GENRE: 8 дублей по такту. «Разных» — различных дублей по барабанам (бочка+снейр+CH+OH во всех тактах дубля).

| Режим | MATERIAL BASE → Corpus (из 16) | GENRE BASE → Corpus (из 8) | Повторов кита подряд BASE → Corpus (MATERIAL / GENRE) | Китов BASE → Corpus (MATERIAL / GENRE) | Бас = BASE | BPM = BASE |
|---|---|---|---|---|---|---|
| Lo-Fi 37 | 12 → 15 | 2 → 8 | 3 → 0 / 5 → 0 | 7 → 5 / 2 → 5 | 64/64, 8/8 | 64/64, 8/8 |

- Старые рецепты 0..28 байт-в-байт против ce726a51 (`compare_takes_between_builds.sh`): PASS, 32/32 наборов.
- В 4-м такте фразы Corpus слышен подхват (снейр на 0-based 14, 15), хэт на этих шагах снят.

## Проверено

- `test_genre_lab_lofi_drums` (g++ -std=c++17 -Wall -Wextra -Werror, как в `run_host_tests.sh`), через `GenreIdiom::apply`: 23 040 случаев матрицы; каждый элемент таблиц достижим; соседние `G` меняют кит; нечётные press доходят до всех китов; контракт P1/CALM/LIVELY; бас и Synth B рецепта 37 равны Lo-Fi BASE (64 press × 5 тактов × 3 живости × 3 уровня); BASE, 12–15 и Corpus-ID других режимов, а также 37 вне Lo-Fi барабаны не трогают — PASS.
- Гейты: `test_genre_lab_lofi_drums_source.py` (в т. ч. строка вызова), `test_preflash_build_source_regressions.py`, `test_generation_orthogonality_source_regressions.py`, `test_generation_attempt_source_regressions.py` — PASS.
- `run_gf2_0r_recipe_catalog_tests.sh` (profiles=53 non_base=37) и `test_hgs_genre_policy` — PASS.

## НЕ ПРОВЕРЕНО

- полный `run_host_tests.sh` (запускает координатор на сведённой ветке), в т. ч. `test_generation_attempt_semantics` из stage13;
- Synth B в замере gen_probe (эмиттер его не выводит; равенство — только юнит-тестом на уровне идиомы);
- клэп и перкуссия в замере (эмиттер их не выводит);
- звучание на эмуляторе, устройстве и SEQTRAK.

"""Measure P2/P3 on the committed grid. House retains its stricter separate gates."""
import json
from pathlib import Path
import sys
from house_review import MODES, RECIPES


def summary(report):
    rows = []
    for mode, name in enumerate(MODES):
        for recipe in (0, *RECIPES[mode]):
            for path in ('genre', 'material'):
                for harmony in ('legacy', 'graph'):
                    key = f'{name}/{path}/{harmony}/undo/{recipe}/'
                    p2, p3 = [report['groups'][key + p] for p in ('P2', 'P3')]
                    changed, n = report['pairs']['style/' + key + 'P3']['changed_takes']
                    assert n == 16 and p2['AB'][1] == p3['AB'][1] == 16
                    rows.append((name, recipe, path, harmony, p2['AB'][0], p3['AB'][0], changed))
    return rows


if __name__ == '__main__':
    rows = summary(json.loads(Path(sys.argv[1]).read_text()))
    assert len(rows) == 236
    print('genre recipe path harmony P2 P3 contrast')
    for row in rows:
        print(*row)
    failed = [r for r in rows if min(r[4:6]) < 8 or r[6] < 12]
    print(f'{len(rows)-len(failed)}/{len(rows)} sets reach 8 pairs per style and 12 changed takes',
          file=sys.stderr)
    if '--check' in sys.argv and failed:
        raise SystemExit(1)

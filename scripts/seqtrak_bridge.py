#!/usr/bin/env python3
"""Find the connected Cardputer and SEQTRAK and start their MIDI bridge."""

import os
from pathlib import Path
import sys
import time


def midi_device(card_name):
    matches = []
    for card in sorted(Path('/proc/asound').glob('card[0-9]*')):
        try:
            if (card / 'id').read_text().strip().casefold() != card_name.casefold():
                continue
        except OSError:
            continue
        number = card.name.removeprefix('card')
        matches.append(Path(f'/dev/snd/midiC{number}D0'))
    if len(matches) != 1:
        raise RuntimeError(f'{card_name}: найдено устройств {len(matches)}, требуется одно. '
                           'Проверьте USB-подключение и cat /proc/asound/cards.')
    if not matches[0].exists():
        raise RuntimeError(f'{card_name}: MIDI-порт {matches[0]} недоступен.')
    return matches[0]


def main():
    root = Path(__file__).resolve().parent.parent
    bridge = root / 'scripts/seqtrak_midi_bridge.py'
    if not bridge.is_file():
        bridge = root / '.claude/worktrees/0941-seqtrak-melody/scripts/seqtrak_midi_bridge.py'
    if not bridge.is_file():
        raise RuntimeError(f'Скрипт моста не найден: {bridge}')
    # Check SEQTRAK first so an unplugged instrument is reported explicitly.
    seqtrak = midi_device('SEQTRAK')
    cardputer = midi_device('Cardputer')
    serials = sorted(p for p in Path('/dev/serial/by-id').glob('*')
                     if 'cardputer' in p.name.casefold())
    if len(serials) > 1:
        raise RuntimeError('Найдено несколько serial-портов Cardputer; выберите порт вручную.')
    trace = Path('/tmp') / f'seqtrak-bridge-{time.strftime("%Y%m%d-%H%M%S")}-{time.time_ns() % 1000000000:09d}.jsonl'
    args = [sys.executable, '-u', str(bridge), '--cardputer', str(cardputer),
            '--seqtrak', str(seqtrak), '--log', str(trace)]
    if serials:
        args += ['--serial', str(serials[0])]
    else:
        print('Serial Cardputer не найден: MIDI-мост запустится без serial-лога.', flush=True)
    print(f'Cardputer: {cardputer}; SEQTRAK: {seqtrak}\nЛог: {trace}', flush=True)
    os.execv(sys.executable, args)


if __name__ == '__main__':
    try:
        main()
    except (OSError, RuntimeError) as error:
        print(f'Мост не запущен: {error}', file=sys.stderr)
        sys.exit(1)

"""Send the number of unchecked Markdown tasks, never their contents."""
import argparse
from pathlib import Path
import sys
import re
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from shuniu_cards import publish


def count(lines):
    return sum(bool(re.match(r'^\s*[-*+] \[ \](?:\s|$)', line)) for line in lines)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('tasks', type=argparse.FileType('r', encoding='utf-8'))
    args = parser.parse_args()
    with args.tasks as lines:
        total = count(lines)
    try:
        publish('todos', f'TODO: {total} OPEN', 90)
    except OSError as exc:
        parser.error(f'Cannot reach Shuniu companion: {exc}')

"""Collect embedded notices from the SDL source used by the package."""

from collections import defaultdict
from pathlib import Path
import re
import sys


def main():
    source, output = map(Path, sys.argv[1:])
    comments = re.compile(r'/\*.*?\*/|(?:^[ \t]*//[^\n]*\n)+|<!--.*?-->|<copyright>.*?</copyright>', re.M | re.S)
    license_terms = re.compile(
        r'spdx-license-identifier|permission (?:is hereby granted|to use|is granted)|'
        r'redistribution and use|public domain|apache license|'
        r'copyright[^\n]*(?:sun microsystems|microsoft)|'
        r'altered source versions|all rights reserved', re.I)
    notices = defaultdict(list)
    for folder in ('src', 'include', 'wayland-protocols'):
        for path in sorted((source / folder).rglob('*')):
            if path.suffix not in ('.c', '.h', '.m', '.mm', '.cpp', '.xml', '.cc', '.inc'):
                continue
            text = path.read_text(encoding='utf-8', errors='replace')
            for match in comments.finditer(text):
                notice = match[0].strip()
                if 'Altered source versions must be plainly marked' in notice and (
                    notice.count('Copyright') == 1 and 'Sam Lantinga' in notice
                ):
                    continue  # This standard SDL header is covered by LICENSE.txt.
                if license_terms.search(notice):
                    notices[notice].append(path.relative_to(source).as_posix())
    with output.open('w', encoding='utf-8', newline='\n') as stream:
        stream.write('Embedded notices from the pinned SDL source distribution.\n')
        for notice, paths in notices.items():
            stream.write('\n' + ', '.join(dict.fromkeys(paths)) + '\n' + notice + '\n')


if __name__ == '__main__':
    main()

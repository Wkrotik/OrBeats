"""Audit the Quest 1.40.8_7379 listing without fetching mod packages or running mod code."""
import argparse
import concurrent.futures
import csv
from html.parser import HTMLParser
from pathlib import Path
import re
from urllib.error import HTTPError, URLError
from urllib.parse import unquote, quote
from urllib.request import urlopen

URL = 'https://mods.bsquest.xyz/1.40.8_7379/'
RELEASE = re.compile(r'https://github.com/([\w.-]+/[\w.-]+)/releases/download/([^/]+)/[^/]+\.qmod$', re.I)


class Catalog(HTMLParser):
    current = None

    def __init__(self):
        super().__init__()
        self.mods = {}

    def handle_starttag(self, tag, attrs):
        fields = dict(attrs)
        if tag == 'mod-card':
            self.current = fields['data-mod-id']
            if self.current in self.mods or not re.fullmatch(r'[\w.+-]+', self.current):
                raise ValueError(self.current)
            self.mods[self.current] = ['optional']
        if not self.current:
            return
        row = self.mods[self.current]
        if tag == 'core-mod-info':
            row[0] = 'core'
        match = RELEASE.fullmatch(fields.get('data-download-link') or fields.get('href') or '')
        if match and len(row) == 1:
            repo, version = match.groups()
            version = unquote(version)
            if not re.fullmatch(r'[\w.+-]+', version):
                raise ValueError(version)
            row.extend([repo, version])

    def handle_endtag(self, tag):
        if tag == 'mod-card':
            self.current = None


def probe(row):
    kind, repo, tag = row
    # This is a triage hint, not permission. Verify the actual file and all bundled dependencies before use.
    url = f'https://raw.githubusercontent.com/{repo}/{quote(tag)}/LICENSE'
    try:
        with urlopen(url, timeout=12) as response:
            text = response.read(65536).decode('utf8', 'replace').strip()
    except HTTPError as e:
        return 'no root LICENSE' if e.code == 404 else f'HTTP {e.code}'
    except (TimeoutError, URLError):
        return 'unverified'
    if text.startswith('MIT License'):
        return 'MIT'
    if text.startswith('GNU GENERAL PUBLIC LICENSE') and 'Version 3,' in text[:160]:
        return 'GPLv3'
    return 'review text'


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--html', type=Path, help='Saved listing instead of the website')
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    catalog = Catalog()
    catalog.feed(args.html.read_text() if args.html else urlopen(URL, timeout=20).read().decode())
    catalog.close()
    rows = catalog.mods
    if sum(r[0] == 'core' for r in rows.values()) != 11 or any(len(r) != 3 for r in rows.values()):
        raise SystemExit('Review catalog markup or changes: ' + str([k for k, r in rows.items() if len(r) != 3]))
    with concurrent.futures.ThreadPoolExecutor(4) as workers:
        statuses = list(workers.map(probe, rows.values()))
    with args.output.open('w', newline='') as out:
        writer = csv.writer(out, lineterminator='\n')
        writer.writerow(['id', 'group', 'github', 'release_tag', 'root_LICENSE_hint'])
        for (key, row), status in zip(rows.items(), statuses):
            writer.writerow([key, *row, status])

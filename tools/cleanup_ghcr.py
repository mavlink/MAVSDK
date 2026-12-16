#!/usr/bin/env python3
"""
Delete old PR-specific Docker images from the GitHub Container Registry.

Looks at the container packages of the org whose name starts with
PACKAGE_PREFIX and deletes the versions that are older than MAX_AGE_DAYS and
either only carry PR tags (TAG_PREFIX) or are untagged (superseded builds).

Environment variables:
    - GITHUB_TOKEN: token with packages read/delete access (required)
    - TARGET_ORG: org that owns the packages (default: 'mavlink')
    - PACKAGE_PREFIX: only touch packages starting with this (default: 'mavsdk-')
    - TAG_PREFIX: tag prefix of PR images (default: 'pr-')
    - MAX_AGE_DAYS: maximum age in days (default: 7)
    - DRY_RUN: 'true' to only print what would be deleted (default: 'false')
"""

import os
import sys
from datetime import datetime, timedelta, timezone

import requests

GITHUB_TOKEN = os.environ.get('GITHUB_TOKEN')
TARGET_ORG = os.environ.get('TARGET_ORG', 'mavlink')
PACKAGE_PREFIX = os.environ.get('PACKAGE_PREFIX', 'mavsdk-')
TAG_PREFIX = os.environ.get('TAG_PREFIX', 'pr-')
MAX_AGE_DAYS = int(os.environ.get('MAX_AGE_DAYS', 7))
DRY_RUN = os.environ.get('DRY_RUN', 'false').lower() == 'true'

API = 'https://api.github.com'

if not GITHUB_TOKEN:
    print("Error: GITHUB_TOKEN is not set.")
    sys.exit(1)

session = requests.Session()
session.headers.update({
    'Authorization': f'Bearer {GITHUB_TOKEN}',
    'Accept': 'application/vnd.github+json',
    'X-GitHub-Api-Version': '2022-11-28',
})


def get_paginated(url, params=None):
    params = dict(params or {}, per_page=100)
    while url:
        response = session.get(url, params=params)
        response.raise_for_status()
        yield from response.json()
        url = response.links.get('next', {}).get('url')
        params = None


def should_delete(version, cutoff):
    updated = datetime.fromisoformat(version['updated_at'].replace('Z', '+00:00'))
    if updated >= cutoff:
        return False
    tags = version.get('metadata', {}).get('container', {}).get('tags', [])
    return all(tag.startswith(TAG_PREFIX) for tag in tags)


def process_package(name, cutoff):
    print(f"\nProcessing package: {TARGET_ORG}/{name}")
    versions_url = f'{API}/orgs/{TARGET_ORG}/packages/container/{name}/versions'
    deleted = 0
    for version in list(get_paginated(versions_url)):
        if not should_delete(version, cutoff):
            continue
        tags = version.get('metadata', {}).get('container', {}).get('tags', [])
        label = ', '.join(tags) if tags else '<untagged>'
        if DRY_RUN:
            print(f"  [DRY RUN] Would delete {label} (updated {version['updated_at']})")
        else:
            response = session.delete(f"{versions_url}/{version['id']}")
            if response.ok:
                print(f"  Deleted {label} (updated {version['updated_at']})")
            else:
                print(f"  Failed to delete {label}: {response.status_code} {response.text}")
                continue
        deleted += 1
    return deleted


def main():
    cutoff = datetime.now(timezone.utc) - timedelta(days=MAX_AGE_DAYS)
    print(f"Cleaning up ghcr.io/{TARGET_ORG}/{PACKAGE_PREFIX}* versions older than {cutoff:%Y-%m-%d}")
    if DRY_RUN:
        print("DRY RUN: nothing will be deleted")

    packages = [p['name'] for p in get_paginated(
        f'{API}/orgs/{TARGET_ORG}/packages', {'package_type': 'container'})
        if p['name'].startswith(PACKAGE_PREFIX)]
    print(f"Found {len(packages)} packages")

    total = sum(process_package(name, cutoff) for name in packages)
    print(f"\n{'Would delete' if DRY_RUN else 'Deleted'} {total} versions")


if __name__ == '__main__':
    main()

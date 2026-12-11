// SPDX-License-Identifier: Apache-2.0
import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { validateTheme } from '../src/theme.mjs';

const contract = JSON.parse(await readFile(new URL('./fixtures/theme-contract.json', import.meta.url), 'utf8'));
test('JavaScript accepts the same versioned native-manager theme contract fixtures', () => {
  for (const item of contract.cases) {
    if (item.valid) assert.doesNotThrow(() => validateTheme(item.theme), item.name);
    else assert.throws(() => validateTheme(item.theme), undefined, item.name);
  }
});

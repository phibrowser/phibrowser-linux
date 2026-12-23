// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { fireEvent, screen } from '@testing-library/react';
import { act } from 'react';
import { expect, test } from 'vitest';

test('the entry file shows the page, names it and keeps the web context menu off', async () => {
  const root = document.createElement('div');
  root.id = 'root';
  document.body.append(root);
  await act(async () => {
    await import('./main');
  });
  expect(screen.getByRole('heading', { level: 1 }).textContent).toBe('Bookmarks');
  expect(fireEvent.contextMenu(document.body)).toBe(false);
  expect(document.documentElement.lang).toBe('en');
  expect(document.title).toBe('Bookmarks');
});

// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { fireEvent, render, screen } from '@testing-library/react';
import { afterEach, expect, it, vi } from 'vitest';
import { createClientStore, FakeBridge } from '../bridge';
import { ExtensionsMenuButton } from './ExtensionsMenuButton';

afterEach(() => {
  vi.restoreAllMocks();
  vi.unstubAllGlobals();
});

it('anchors repeated clicks at the current edges and ignores a retired row observer', () => {
  const observe = vi.fn();
  const disconnect = vi.fn();
  let report!: () => void;
  vi.stubGlobal(
    'ResizeObserver',
    class {
      constructor(callback: () => void) {
        report = callback;
      }
      observe = observe;
      disconnect = disconnect;
    },
  );
  const box = new DOMRect(100.7, 5.7, 23.6, 24.6);
  vi.spyOn(HTMLButtonElement.prototype, 'getBoundingClientRect').mockReturnValue(box);
  const bridge = new FakeBridge();
  const page = render(
    <div className="row address">
      <ExtensionsMenuButton client={createClientStore(bridge)} shown />
    </div>,
  );
  const button = screen.getByRole('button', { name: 'Extensions' });
  expect(observe.mock.calls).toEqual([[button.parentElement]]);
  const anchor = { x: 101, y: 6, width: 23, height: 24 };
  expect(bridge.sent).toEqual([{ type: 'extensions_button', ...anchor }]);
  bridge.sent.length = 0;
  fireEvent.mouseDown(button, { button: 0 });
  fireEvent.click(button);
  box.x = 200.7;
  fireEvent.mouseDown(button, { button: 0 });
  fireEvent.click(button);
  const menu = {
    type: 'extensions_menu',
    ...anchor,
    view_width: window.innerWidth,
    view_height: window.innerHeight,
  };
  expect(bridge.sent).toEqual([
    { type: 'extensions_press', left: true },
    menu,
    { type: 'extensions_press', left: true },
    { ...menu, x: 201 },
  ]);
  page.unmount();
  expect(disconnect).toHaveBeenCalledOnce();
  bridge.sent.length = 0;
  report();
  expect(bridge.sent).toEqual([]);
});

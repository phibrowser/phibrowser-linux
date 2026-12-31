// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useLayoutEffect, useRef } from 'react';
import type { Bridge } from '../bridge';
import { boxOf } from '../app/box-of';
import { keepPageKeyboard } from '../app/press-keyboard';

/**
 * Chromium uses the last laid-out button box for bubbles. The popup uses
 * the box at activation time. A press tells the host when a second click
 * dismissed its popup, so that the following click does not reopen it.
 */
export function useExtensionsButton(
  target: Pick<Bridge, 'send'>,
  placement: 'address' | 'toolbar',
  shown: boolean,
) {
  const button = useRef<HTMLButtonElement>(null);
  const reportNow = useRef<(() => void) | null>(null);
  const last = useRef('');
  const toolbar = placement === 'toolbar';
  useLayoutEffect(() => {
    const element = button.current;
    // A faded address row still anchors bubbles (rule 49). An absent
    // toolbar reports its first valid box again when it comes back.
    if (!element || (toolbar && !shown)) {
      last.current = '';
      return;
    }
    const report = () => {
      if (reportNow.current !== report) return;
      const anchor = boxOf(element.getBoundingClientRect());
      if (!usableAnchor(anchor)) return;
      const key = JSON.stringify(anchor);
      if (last.current === key) return;
      last.current = key;
      target.send({ type: 'extensions_button', ...anchor });
    };
    reportNow.current = report;
    const observer = new ResizeObserver(report);
    const place = element.closest(toolbar ? '.kiosk-toolbar' : '.web-header, .row.address');
    if (place) observer.observe(place);
    if (toolbar) {
      observer.observe(element);
      window.addEventListener('resize', report);
    }
    return () => {
      reportNow.current = null;
      observer.disconnect();
      if (toolbar) window.removeEventListener('resize', report);
    };
  }, [target, toolbar, shown]);

  // Remeasure after every render, including pin and fit changes that
  // move the button without resizing its container.
  useLayoutEffect(() => {
    if (toolbar) reportNow.current?.();
  });
  useEffect(() => {
    if (!toolbar) reportNow.current?.();
  });

  return {
    extensionsButtonRef: button,
    beforePress(event: MouseEvent) {
      // The popup restores the keyboard owner it finds when it opens.
      keepPageKeyboard(target, event, { left: true });
    },
    onExtensionsPress(left: boolean) {
      target.send({ type: 'extensions_press', left });
    },
    onExtensions(anchor: ReturnType<typeof boxOf>) {
      target.send({
        type: 'extensions_menu',
        ...anchor,
        view_width: window.innerWidth,
        view_height: window.innerHeight,
      });
    },
  };
}

export function usableAnchor(anchor: ReturnType<typeof boxOf>) {
  return anchor.width > 0 && anchor.height > 0 && Object.values(anchor).every(Number.isFinite);
}

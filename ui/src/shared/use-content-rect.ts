// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useLayoutEffect, useRef } from 'react';
import type { Bridge } from '../bridge';

/**
 * Report the remaining page area in the frame that moved it. Layout changes
 * can move its origin without a resize. The first navigation of a dedicated
 * shell also replays a measurement that may have preceded host registration.
 */
export function useContentRect(
  target: Pick<Bridge, 'send'>,
  headerAllowed: boolean,
  hasNavigation = false,
) {
  const content = useRef<HTMLElement>(null);
  const last = useRef<{ target: typeof target; key: string } | null>(null);
  useLayoutEffect(() => {
    const element = content.current;
    if (!element) return;
    let live = true;
    const report = () => {
      if (!live) return;
      const box = element.getBoundingClientRect();
      // Content sizes are independent CSS dimensions. Anchors round edges.
      const x = Math.round(box.left);
      const y = Math.round(box.top);
      const width = Math.round(box.width);
      const height = Math.round(box.height);
      if (width <= 0 || height <= 0 || ![x, y, width, height].every(Number.isFinite)) return;
      const key = JSON.stringify([hasNavigation, x, y, width, height]);
      if (last.current?.target === target && last.current.key === key) return;
      last.current = { target, key };
      target.send({ type: 'content_rect', x, y, width, height });
    };
    const observer = new ResizeObserver(report);
    observer.observe(element);
    window.addEventListener('resize', report);
    report();
    return () => {
      live = false;
      observer.disconnect();
      window.removeEventListener('resize', report);
    };
  }, [target, headerAllowed, hasNavigation]);
  return content;
}

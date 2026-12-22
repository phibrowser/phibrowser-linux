// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useRef, type RefObject } from 'react';

/**
 * Whether the page's latest pointer move was real: it moved, or it is
 * somewhere else than last seen (the first move after the pointer comes back
 * from another surface has no movement). A page that has never seen the
 * pointer takes a move with no movement as not real. For a component that
 * stays: what it saw before the Space strip came counts too.
 */
export function useRealPointerMove(): RefObject<boolean> {
  const lastSeen = useRef<{ readonly x: number; readonly y: number } | null>(null);
  const realMove = useRef(false);
  useEffect(() => {
    const onMove = (event: PointerEvent) => {
      const last = lastSeen.current;
      realMove.current =
        event.movementX !== 0 ||
        event.movementY !== 0 ||
        (last !== null && (last.x !== event.clientX || last.y !== event.clientY));
      lastSeen.current = { x: event.clientX, y: event.clientY };
    };
    document.addEventListener('pointermove', onMove, true);
    return () => {
      document.removeEventListener('pointermove', onMove, true);
    };
  }, []);
  return realMove;
}

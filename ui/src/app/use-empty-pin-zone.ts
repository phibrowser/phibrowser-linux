// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useState, type RefObject } from 'react';
import { dragOf, isOver, onSidebarDragEnd } from './sidebar-drag';

/** The zone's height (Mac PinnedTabViewController.swift:332). */
export const EMPTY_ZONE_HEIGHT = 100;

/**
 * Whether the drop zone for the first pinned tab is open. While nothing is
 * pinned (`empty`) it opens once a dragged tab, tab group or bookmark row is
 * above the tab area, inside the sidebar's width, and stays for the rest of that
 * drag wherever the pointer goes; it closes when the drag ends or a tab is pinned
 * (Mac PinnedTabViewController.swift:995-1029). As on Mac it opens for a folder
 * and a group too, which use-pin-drag.ts then does not take. `region`: the grid's
 * element, which has no box while the zone is closed.
 */
export function useEmptyPinZone(region: RefObject<HTMLElement | null>, empty: boolean): boolean {
  const [open, setOpen] = useState(false);
  useEffect(() => {
    const sidebar = region.current?.closest<HTMLElement>('.sidebar');
    if (!empty || !sidebar) return undefined;
    const onOver = (event: DragEvent) => {
      const dragged = dragOf(event);
      if (!dragged || dragged.kind === 'pin' || !isOver(sidebar, event)) return;
      const tabs = sidebar.querySelector('.tabs');
      if (tabs && event.clientY < tabs.getBoundingClientRect().top) setOpen(true);
    };
    const close = () => {
      setOpen(false);
    };
    // An element the pointer has just come onto may get a dragenter alone.
    sidebar.addEventListener('dragenter', onOver);
    sidebar.addEventListener('dragover', onOver);
    const stopListening = onSidebarDragEnd(close);
    return () => {
      close();
      stopListening();
      sidebar.removeEventListener('dragenter', onOver);
      sidebar.removeEventListener('dragover', onOver);
    };
  }, [region, empty]);
  return open && empty;
}

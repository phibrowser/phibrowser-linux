// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import type { ClientStore } from '../bridge';

/** The menus' Change Icon... and Edit Theme: the client asks where the picker hangs from. */
export type PickerQuestion = 'open_icon_picker' | 'open_theme_picker';

type Box = Pick<DOMRect, 'left' | 'top' | 'right' | 'bottom'>;

/** The part of `box` inside `view`, null when nothing of it shows. */
export function visiblePart(box: Box, view: Box): Box | null {
  const left = Math.max(box.left, view.left);
  const top = Math.max(box.top, view.top);
  const right = Math.min(box.right, view.right);
  const bottom = Math.min(box.bottom, view.bottom);
  return left < right && top < bottom ? { left, top, right, bottom } : null;
}

/**
 * Answers `question`: the pickers are the overlay's; the page says where the
 * item of the Space `spaceId` is and how large the client area is, with the
 * action of the picker that asked.
 */
export function answerPicker(
  client: ClientStore,
  question: PickerQuestion,
  spaceId: string,
  box: Box,
): void {
  const x = Math.max(0, Math.round(box.left));
  const y = Math.max(0, Math.round(box.top));
  client.send({
    type: question === 'open_icon_picker' ? 'icon_picker' : 'theme_picker',
    space_id: spaceId,
    x,
    y,
    width: Math.max(0, Math.round(box.right) - x),
    height: Math.max(0, Math.round(box.bottom) - y),
    view_width: window.innerWidth,
    view_height: window.innerHeight,
  });
}

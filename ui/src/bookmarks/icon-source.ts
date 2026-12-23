// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { createContext } from 'react';

/**
 * Where the rows' favicons are: the page's own panel, 0 until the client
 * named it, and the epoch the client raises whenever an icon may have
 * arrived. No timer.
 */
export interface IconSource {
  readonly panel: number;
  readonly epoch: number;
}
export const IconContext = createContext<IconSource>({ panel: 0, epoch: 0 });

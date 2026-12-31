// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import { createWebUiBridge } from '../bridge';
import { applyDocument } from '../shared/i18n/format';
import { KioskPage } from './KioskPage';

const rootElement = document.getElementById('root');
if (!rootElement) throw new Error('kiosk.html has no #root');

applyDocument();
// KioskPage reports ready after subscribing, including for a synchronous first reply.
const bridge = createWebUiBridge();
const root = createRoot(rootElement);
root.render(
  <StrictMode>
    <KioskPage bridge={bridge} />
  </StrictMode>,
);

window.addEventListener('pagehide', function leave(event) {
  if (event.persisted) return;
  window.removeEventListener('pagehide', leave);
  root.unmount();
});

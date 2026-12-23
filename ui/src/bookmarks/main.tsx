// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { StrictMode } from 'react';
import { createRoot } from 'react-dom/client';
import { applyDocument } from '../shared/i18n/format';
import { swallowContextMenu } from '../context-menu';
import { encodeBookmarksMessage, parseBookmarksMessage } from '../bridge/bookmarks-protocol';
import { createPageBridge } from '../bridge/page-bridge';
import { BookmarksApp } from './BookmarksApp';
import { t } from './i18n';
import './bookmarks.css';

const rootElement = document.getElementById('root');
if (!rootElement) throw new Error('bookmarks.html has no #root');

// The page runs in chrome://phi-shell/bookmarks.html and talks to
// client/bookmark_manager_page.
const bridge = createPageBridge(parseBookmarksMessage, encodeBookmarksMessage, 'phi-bookmarks');

applyDocument(t('bookmarkManager.tab.title'));
swallowContextMenu();
createRoot(rootElement).render(
  <StrictMode>
    <BookmarksApp bridge={bridge} />
  </StrictMode>,
);

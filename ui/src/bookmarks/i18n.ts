// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

// The Bookmarks page's texts (i18n/README.md).
import bookmarks from '../../../i18n/en/bookmarks.json';
import { makeI18n } from '../shared/i18n';

export const { t, tn, formatCount } = makeI18n(bookmarks);

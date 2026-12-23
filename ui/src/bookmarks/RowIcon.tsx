// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useContext, useState } from 'react';
import { PhiDefaultIcon } from '../app/PhiDefaultIcon';
import { usesPhiDefaultIcon } from '../app/phi-default-icon';
import { t } from './i18n';
import { IconContext, type IconSource } from './icon-source';

/** What stands for an icon that is not there (Mac BookmarkManagerCellView.swift:440-447). */
function Globe() {
  return (
    <svg
      className="bookmarks-globe"
      viewBox="0 0 16 16"
      role="img"
      aria-label={t('bookmarkManager.faviconPlaceholderAccessibilityLabel')}
    >
      <circle cx="8" cy="8" r="6.5" />
      <ellipse cx="8" cy="8" rx="2.8" ry="6.5" />
      <path d="M1.5 8h13M2.6 4.8h10.8M2.6 11.2h10.8" />
    </svg>
  );
}

/**
 * The favicon over the globe, which stays until the image has loaded. An
 * image that was not there is asked for again at the next epoch, which names
 * another file, so the answer is not the cached one; a loaded one never is.
 * The image stays in the layout, only transparent, for `loading="lazy"`.
 */
function Favicon({ url, panel, epoch }: { readonly url: string } & IconSource) {
  const [asked, setAsked] = useState(epoch);
  const [answer, setAnswer] = useState<'none' | 'loaded' | 'failed'>('none');
  if (answer === 'failed' && epoch !== asked) {
    setAsked(epoch);
    setAnswer('none');
  }
  return (
    <>
      {answer !== 'loaded' && <Globe />}
      <img
        src={`/historyicon/${String(panel)}/${String(asked)}/${encodeURIComponent(url)}.png`}
        alt=""
        loading="lazy"
        draggable={false}
        className={answer === 'loaded' ? 'loaded' : undefined}
        onLoad={() => {
          setAnswer('loaded');
        }}
        onError={() => {
          setAnswer('failed');
        }}
      />
    </>
  );
}

/** A page's 16 px icon (Mac BookmarkManagerCellView.swift:296-321). */
export function PageIcon({ url }: { readonly url: string }) {
  const source = useContext(IconContext);
  let icon = <Globe />;
  if (usesPhiDefaultIcon(url)) icon = <PhiDefaultIcon size={16} />;
  else if (source.panel !== 0 && url !== '') {
    icon = <Favicon key={`${String(source.panel)} ${url}`} url={url} {...source} />;
  }
  return <span className="bookmarks-icon">{icon}</span>;
}

/** Mac's system symbol "folder" (BookmarkManagerCellView.swift:274-276), drawn here. */
export function FolderIcon() {
  return (
    <svg className="bookmarks-icon bookmarks-folder-icon" viewBox="0 0 16 16" aria-hidden="true">
      <path d="M1.5 4.2a1 1 0 0 1 1-1h3.4l1.4 1.6h6.2a1 1 0 0 1 1 1v6a1 1 0 0 1-1 1h-11a1 1 0 0 1-1-1z" />
    </svg>
  );
}

/**
 * What marks a split bookmark: Mac's system symbols square.split.1x2 for
 * stacked pages and rectangle.split.2x1 for any other layout
 * (BookmarkManagerCellView.swift:418-422), drawn here.
 */
export function SplitMark({ layout }: { readonly layout: string }) {
  const stacked = layout === 'horizontal';
  return (
    <svg
      className="bookmarks-split-mark"
      viewBox="0 0 16 16"
      aria-hidden="true"
      data-layout={stacked ? 'horizontal' : 'vertical'}
    >
      {stacked ? (
        <path d="M4.5 2.5h7a2 2 0 0 1 2 2v7a2 2 0 0 1-2 2h-7a2 2 0 0 1-2-2v-7a2 2 0 0 1 2-2zM2.5 8h11" />
      ) : (
        <path d="M3.5 3h9a2 2 0 0 1 2 2v6a2 2 0 0 1-2 2h-9a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2zM8 3v10" />
      )}
    </svg>
  );
}

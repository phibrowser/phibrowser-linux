// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useLayoutEffect, useRef, useState } from 'react';
import type { Bridge, ShellState } from '../bridge';
import { usableAnchor, useExtensionsButton } from '../shared/use-extensions-button';
import { boxOf } from '../app/box-of';
import { copyToClipboard } from '../app/clipboard';
import { useContentRect } from '../shared/use-content-rect';
import { t } from '../app/i18n';
import { KioskToolbar } from './KioskToolbar';
import './kiosk-page.css';

// The parts of the window's state this page keeps. A message with any other is not for it.
const SLICES: readonly string[] = ['nav', 'content_fullscreen', 'kiosk'];

interface PageState extends Pick<
  ShellState,
  'nav' | 'content_fullscreen' | 'extensions' | 'kiosk'
> {
  readonly bridge: Bridge;
}

// The toolbar needs the result of the write, including a refusal.
function copyAction({ clipboard }: Partial<Navigator>) {
  if (typeof clipboard?.writeText !== 'function') return {};
  return {
    async onCopy(url: string) {
      await clipboard.writeText(url);
      return true;
    },
  };
}

interface KioskPageProps {
  readonly bridge: Bridge;
  /** The dedicated shell must be able to open its own address panel. */
  readonly addressEnabled?: boolean;
  /** Enable only when the host offers a menu without management or site settings. */
  readonly extensionsEnabled?: boolean;
}

export function KioskPage({ bridge, addressEnabled = true, extensionsEnabled }: KioskPageProps) {
  const [page, setPage] = useState<PageState>({ bridge });
  // A new window must never render the previous window's actions, even for one frame.
  if (page.bridge !== bridge) setPage({ bridge });

  const root = useRef<HTMLDivElement>(null);
  const ready = useRef<Bridge | null>(null);
  useLayoutEffect(() => {
    let live = true;
    const unsubscribe = bridge.subscribe((message) => {
      if (!live) return;
      if (message.type === 'copy_url') {
        copyToClipboard(message.text);
        return;
      }
      if (message.type === 'open_kiosk_space_menu') {
        // As a click on the button, which may be gone or disabled by now.
        const list = root.current?.querySelector<HTMLButtonElement>('.kiosk-space-list');
        const anchor = list && !list.disabled && boxOf(list.getBoundingClientRect());
        if (anchor && usableAnchor(anchor)) bridge.send({ type: 'kiosk_space_menu', ...anchor });
        return;
      }
      if (message.type !== 'state') return;
      const { state } = message;
      if (state.extensions && Object.keys(state).length === 1) {
        setPage((prev) => ({ ...prev, ...state }));
        return;
      }
      if (Object.keys(state).some((key) => !SLICES.includes(key))) return;
      setPage((prev) => ({ ...prev, ...state }));
    });
    // Mac: KioskBrowserContentViewController.swift:184-215. Listen before the first update.
    if (ready.current !== bridge) {
      ready.current = bridge;
      bridge.ready();
    }
    return () => {
      live = false;
      unsubscribe();
    };
  }, [bridge]);

  const fullscreen = page.content_fullscreen?.active ?? false;
  const hasNav = page.nav !== undefined;
  const content = useContentRect(bridge, !fullscreen, hasNav);
  const menu = extensionsEnabled ?? page.extensions !== undefined;
  const extensionsButton = useExtensionsButton(bridge, 'toolbar', menu && hasNav && !fullscreen);
  const { kiosk } = page;
  const actions = kiosk && {
    incognito: kiosk.incognito,
    fullscreen: kiosk.fullscreen,
    busy: kiosk.busy,
    ...(kiosk.profile && { profile: kiosk.profile }),
    ...(kiosk.primary_space && { primarySpace: kiosk.primary_space }),
    onOpenInSpace(offer: number) {
      bridge.send({ type: 'kiosk_open_in_space', offer });
    },
    ...(kiosk.space_menu && {
      onSpaceMenu(anchor: ReturnType<typeof boxOf>) {
        bridge.send({ type: 'kiosk_space_menu', ...anchor });
      },
    }),
    ...(kiosk.profile_menu && {
      onProfileMenu(anchor: ReturnType<typeof boxOf>) {
        bridge.send({ type: 'profile_menu', ...anchor });
      },
    }),
  };
  return (
    <div className="kiosk-page" ref={root}>
      {!fullscreen && page.nav && (
        <KioskToolbar
          nav={page.nav}
          {...(kiosk && { keys: kiosk.keys })}
          addressDisabled={!addressEnabled}
          {...copyAction(navigator)}
          {...(actions && { actions })}
          beforePress={(event) => {
            extensionsButton.beforePress(event);
          }}
          {...(menu && extensionsButton)}
          onBack={() => {
            bridge.send({ type: 'nav_back' });
          }}
          onAddress={(text) => {
            // Mac: KioskBrowserWindowController.swift:1171-1185. Centre even on click.
            bridge.send({ type: 'address_panel', text, x: 0, y: 0, width: 0 });
          }}
        />
      )}
      <main
        className="kiosk-content"
        aria-label={t('linux.app.content.regionName')}
        ref={content}
      />
    </div>
  );
}

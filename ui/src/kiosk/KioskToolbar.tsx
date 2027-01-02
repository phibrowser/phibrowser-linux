// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useId, useRef, useState } from 'react';
import type { MouseEvent as ReactMouseEvent } from 'react';
import type { KioskKeys, KioskTarget, NavState, ProfileItem } from '../bridge';
import { boxOf } from '../app/box-of';
import { PhiIcon } from '../app/PhiIcon';
import { usableAnchor } from '../shared/use-extensions-button';
import { ExtensionsButton, type ExtensionButtonActions } from '../shared/ExtensionsButton';
import { t } from '../app/i18n';
import {
  BackIcon,
  CheckIcon,
  ChevronDownIcon,
  HeaderExtensionsIcon,
  LinkIcon,
  ProfileCardGlyph,
} from '../app/icons';
import { displayAddress, displayDomain } from '../overlay/addressText';
import { COPIED_MS } from '../overlay/downloads';
import './kiosk-toolbar.css';

type CopyURL = (url: string) => boolean | Promise<boolean>;

type ShowMenu = (anchor: ReturnType<typeof boxOf>) => void;

// The host resolves the primary Space and owns both menus. It supplies a
// menu action only when a choice is available, and rechecks the choice.
interface KioskActions {
  readonly incognito: boolean;
  readonly fullscreen: boolean;
  readonly busy: boolean;
  readonly profile?: ProfileItem;
  readonly primarySpace?: KioskTarget;
  readonly onOpenInSpace?: (offer: number) => void;
  readonly onSpaceMenu?: ShowMenu;
  readonly onProfileMenu?: ShowMenu;
}

interface KioskToolbarProps extends Partial<ExtensionButtonActions> {
  readonly actions?: KioskActions;
  /** The keys the tooltips name; none until the client has told them. */
  readonly keys?: KioskKeys;
  readonly nav: Pick<NavState, 'can_go_back' | 'url' | 'copy_url'>;
  readonly onBack?: () => void;
  readonly onAddress?: (prefill: string) => void;
  readonly addressDisabled?: boolean;
  readonly onCopy?: CopyURL;
}

// A tooltip names the key of the button's command when it has one (Mac
// CommandShortcutTooltipContent.swift:9-43 draws the keycaps beside the title).
function withKey(title: string, key: string | undefined) {
  return key ? t('linux.kiosk.toolbar.shortcutTooltip', title, key) : title;
}

// Mac: KioskBrowserToolbar.swift:666-679,711-735,752-756.
function CopyButton({
  url,
  shortcut,
  onCopy,
}: {
  readonly url: string;
  readonly shortcut: string | undefined;
  readonly onCopy: CopyURL;
}) {
  const latest = useRef(0);
  const [confirmed, setConfirmed] = useState(0);
  const label = t('settings.shortcuts.command.copyURL');
  useEffect(() => {
    if (!confirmed) return;
    const timer = window.setTimeout(() => {
      setConfirmed(0);
    }, COPIED_MS);
    return () => {
      window.clearTimeout(timer);
    };
  }, [confirmed]);

  async function requestCopy() {
    const request = ++latest.current;
    setConfirmed(0);
    try {
      if ((await onCopy(url)) && request === latest.current) setConfirmed(request);
    } catch {
      // A refused clipboard write gets no confirmation.
    }
  }
  return (
    <button
      type="button"
      title={withKey(label, shortcut)}
      aria-label={label}
      onClick={() => {
        void requestCopy();
      }}
    >
      {confirmed ? <CheckIcon /> : <LinkIcon />}
    </button>
  );
}

// Mac: KioskBrowserToolbar.swift:598-619,1015-1037. The native menu opens
// below the pressed button, which can move when the address bar changes.
function menuButton(label: string, show: ShowMenu, beforePress?: (event: MouseEvent) => void) {
  return {
    'aria-label': label,
    'aria-haspopup': 'menu' as const,
    onMouseDown(event: ReactMouseEvent<HTMLButtonElement>) {
      beforePress?.(event.nativeEvent);
    },
    onClick(event: ReactMouseEvent<HTMLButtonElement>) {
      const anchor = boxOf(event.currentTarget.getBoundingClientRect());
      if (usableAnchor(anchor)) show(anchor);
    },
  };
}

// Mac: KioskBrowserToolbar.swift:131-144,271-302. Back has no slot without history.
export function KioskToolbar({
  nav,
  actions,
  keys,
  onBack,
  onAddress,
  addressDisabled,
  onCopy,
  onExtensions,
  ...extensionActions
}: KioskToolbarProps) {
  // Mac: KioskBrowserToolbar.swift:467-474, OmniBoxViewModel.swift:402-425.
  const descriptionId = useId();
  const profileId = useId();
  // An Incognito page neither moves to a Space nor changes its profile.
  const offered = actions?.incognito ? undefined : actions;
  const {
    busy = false,
    fullscreen = false,
    profile,
    primarySpace,
    onProfileMenu,
    onSpaceMenu,
    onOpenInSpace,
  } = offered ?? {};
  // Mac: KioskBrowserToolbar.swift:518.
  const profileName = profile && (profile.name || profile.id);
  const openTitle = primarySpace ? `${t('kiosk.toolbar.openInSpace')} ${primarySpace.name}` : '';
  const chooseSpace = t('kiosk.toolbar.spaceList.accessibilityLabel');
  const address = displayAddress(nav.url);
  const prefill = address.startsWith('phi://newtab') ? '' : address;
  const domain = displayDomain(prefill);
  const shown = domain || t('sidebar.addressBar.placeholder');
  return (
    <div role="toolbar" className="kiosk-toolbar">
      {nav.can_go_back && onBack && (
        <button
          type="button"
          aria-label={t('browser.webContentHeader.backButton.accessibilityLabel')}
          onClick={() => {
            onBack();
          }}
        >
          <BackIcon />
        </button>
      )}
      <div className="kiosk-address">
        {/* Mac: KioskBrowserToolbar.swift:517-563. */}
        {profile &&
          (onProfileMenu ? (
            <button
              type="button"
              className="kiosk-profile"
              disabled={busy || fullscreen}
              aria-describedby={profileId}
              {...menuButton(
                t('kiosk.toolbar.profileMenu.accessibilityLabel'),
                onProfileMenu,
                extensionActions.beforePress,
              )}
            >
              <ProfileCardGlyph />
              <span id={profileId}>{profileName}</span>
              <ChevronDownIcon />
            </button>
          ) : (
            <span className="kiosk-profile">
              <ProfileCardGlyph />
              <span>{profileName}</span>
            </span>
          ))}
        {onAddress ? (
          <button
            type="button"
            className="kiosk-location"
            disabled={addressDisabled}
            data-placeholder={!domain}
            aria-label={t('linux.app.addressBar.buttonName')}
            aria-describedby={descriptionId}
            onClick={() => {
              onAddress(prefill);
            }}
          >
            <span id={descriptionId}>{shown}</span>
          </button>
        ) : (
          <span className="kiosk-location" data-placeholder={!domain}>
            {shown}
          </span>
        )}
        {onExtensions && (
          <ExtensionsButton toolbar {...extensionActions} onExtensions={onExtensions}>
            <HeaderExtensionsIcon />
          </ExtensionsButton>
        )}
        {onCopy && nav.copy_url !== '' && (
          // A change to either address invalidates even a pending confirmation.
          <CopyButton
            key={JSON.stringify([nav.url, nav.copy_url])}
            url={nav.copy_url}
            shortcut={keys?.copy_url}
            onCopy={onCopy}
          />
        )}
      </div>
      {/* Mac: KioskBrowserToolbar.swift:859-956,978-985. */}
      {primarySpace && (onOpenInSpace ?? onSpaceMenu) && (
        <div className="kiosk-space">
          {onOpenInSpace && (
            // A press begun on one offer must not reach the next, however alike.
            <button
              key={primarySpace.offer}
              type="button"
              className="kiosk-primary"
              disabled={busy}
              aria-label={openTitle}
              title={withKey(openTitle, keys?.open_in_space)}
              onClick={() => {
                onOpenInSpace(primarySpace.offer);
              }}
            >
              <PhiIcon value={primarySpace.icon} name={primarySpace.name} />
            </button>
          )}
          {onSpaceMenu && (
            <button
              type="button"
              className="kiosk-space-list"
              disabled={busy}
              title={withKey(chooseSpace, keys?.choose_space)}
              {...menuButton(chooseSpace, onSpaceMenu, extensionActions.beforePress)}
            >
              <ChevronDownIcon />
            </button>
          )}
        </div>
      )}
    </div>
  );
}

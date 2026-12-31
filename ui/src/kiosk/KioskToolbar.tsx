// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useId, useRef, useState } from 'react';
import type { NavState } from '../bridge';
import { ExtensionsButton, type ExtensionButtonActions } from '../shared/ExtensionsButton';
import { t } from '../app/i18n';
import { BackIcon, CheckIcon, HeaderExtensionsIcon, LinkIcon } from '../app/icons';
import { displayAddress, displayDomain } from '../overlay/addressText';
import { COPIED_MS } from '../overlay/downloads';
import './kiosk-toolbar.css';

type CopyURL = (url: string) => boolean | Promise<boolean>;

interface KioskToolbarProps extends Partial<ExtensionButtonActions> {
  readonly nav: Pick<NavState, 'can_go_back' | 'url' | 'copy_url'>;
  readonly onBack?: () => void;
  readonly onAddress?: (prefill: string) => void;
  readonly addressDisabled?: boolean;
  readonly onCopy?: CopyURL;
}

// Mac: KioskBrowserToolbar.swift:711-735,752-756.
function CopyButton({ url, onCopy }: { readonly url: string; readonly onCopy: CopyURL }) {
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
      title={label}
      aria-label={label}
      onClick={() => {
        void requestCopy();
      }}
    >
      {confirmed ? <CheckIcon /> : <LinkIcon />}
    </button>
  );
}

// Mac: KioskBrowserToolbar.swift:131-144,271-302. Back has no slot without history.
export function KioskToolbar({
  nav,
  onBack,
  onAddress,
  addressDisabled,
  onCopy,
  onExtensions,
  ...extensionActions
}: KioskToolbarProps) {
  // Mac: KioskBrowserToolbar.swift:467-474, OmniBoxViewModel.swift:402-425.
  const descriptionId = useId();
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
            onCopy={onCopy}
          />
        )}
      </div>
    </div>
  );
}

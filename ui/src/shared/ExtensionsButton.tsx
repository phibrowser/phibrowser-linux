// Copyright 2026 Phinomenon Inc. All rights reserved.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import type { ReactNode, Ref } from 'react';
import { boxOf } from '../app/box-of';
import { t } from '../app/i18n';
import { usableAnchor } from './use-extensions-button';

export interface ExtensionButtonActions {
  readonly onExtensions: (anchor: ReturnType<typeof boxOf>) => void;
  readonly beforePress?: (event: MouseEvent) => void;
  readonly onExtensionsPress?: (left: boolean) => void;
  readonly extensionsButtonRef?: Ref<HTMLButtonElement>;
}

// Mac HeaderExtensionMenuButton is also used in KioskBrowserToolbar.swift:636-641.
export function ExtensionsButton({
  extensionsButtonRef,
  onExtensions,
  onExtensionsPress,
  children,
  className,
  toolbar = false,
  beforePress,
}: ExtensionButtonActions & {
  readonly children: ReactNode;
  readonly className?: string;
  readonly toolbar?: boolean;
}) {
  const label = t('browser.webContentHeader.extensionsButton.accessibilityLabel');
  return (
    <button
      ref={extensionsButtonRef}
      type="button"
      className={className}
      aria-label={label}
      title={toolbar ? undefined : label}
      onMouseDown={(event) => {
        beforePress?.(event.nativeEvent);
        onExtensionsPress?.(event.button === 0);
      }}
      onClick={(event) => {
        const anchor = boxOf(event.currentTarget.getBoundingClientRect());
        if (!toolbar || usableAnchor(anchor)) onExtensions(anchor);
      }}
    >
      {children}
    </button>
  );
}

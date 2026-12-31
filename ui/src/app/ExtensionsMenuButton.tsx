// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import type { ReactNode } from 'react';
import type { ClientStore } from '../bridge';
import { ExtensionsButton } from '../shared/ExtensionsButton';
import { useExtensionsButton } from '../shared/use-extensions-button';
import { ExtensionsIcon } from './icons';

/**
 * The last control of the address row (Mac SideAddressBar.swift:719-724,
 * :778-812): a click asks the client for the extensions popup under it.
 * The client places the popup and, as for the "..."
 * button and the downloads popup, is told of a press on the button so that the
 * click that closed its popup does not open it again (Mac's button toggles,
 * :829-832). Mac gives it no tooltip; "Extensions", the popup's title, is a
 * Linux choice.
 */
export function ExtensionsMenuButton({
  client,
  shown,
  className = 'address-control',
  icon = <ExtensionsIcon />,
}: {
  readonly client: ClientStore;
  /** The address row shows its controls. */
  readonly shown: boolean;
  /** The button's look: the bar's control, or the Balanced header's. */
  readonly className?: string;
  /** The image: Mac's two places draw two (the bar's sliders, the header's puzzle piece). */
  readonly icon?: ReactNode;
}) {
  const actions = useExtensionsButton(client, 'address', shown);
  return (
    <ExtensionsButton {...actions} className={className}>
      {icon}
    </ExtensionsButton>
  );
}

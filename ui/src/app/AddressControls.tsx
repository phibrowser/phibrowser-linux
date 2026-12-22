// Copyright 2026 Phinomenon Inc.
// Licensed under the Apache License, Version 2.0; see the LICENSE file.

import { useEffect, useLayoutEffect, useRef, useState, useSyncExternalStore } from 'react';
import type { ClientStore, ExtensionItem } from '../bridge';
import { badgeColour } from '../shared/extension-colour';
import { useCopied } from '../overlay/useCopied';
import { copyToClipboard } from './clipboard';
import { t } from './i18n';
import { forcePinnedLast } from './extension-drag';
import { useShownPinned } from './extension-placement';
import { ExtensionsMenuButton } from './ExtensionsMenuButton';
import { CheckIcon, LinkIcon, PuzzleIcon, ReaderIcon } from './icons';
import { keepPageKeyboard } from './press-keyboard';
import { SiteMenuButton } from './SiteMenuButton';
import { useExtensionDrag } from './use-extension-drag';

/**
 * Copies the page's address (Mac SideAddressBar.swift:28-54, :591-600): the
 * client's `copy_url`, the string the tab menu's Copy Link copies, written
 * here in the click (the client has no clipboard of its own on Linux). The
 * tooltip names Copy URL's key when it has one (:43-49). The checkmark shows for 1 s whether or
 * not there was anything to copy, as Mac's button does (HoverableButton.swift:163-175).
 */
function CopyLinkButton({ client }: { readonly client: ClientStore }) {
  const { copied, copy } = useCopied();
  const key = useSyncExternalStore(
    client.subscribe,
    () => client.getState().shortcut_keys?.copy_url ?? '',
  );
  return (
    <button
      type="button"
      className="address-control"
      aria-label={t('sidebar.addressBar.copyLinkButtonTooltip')}
      title={
        key === ''
          ? t('sidebar.addressBar.copyLinkButtonTooltip')
          : t('linux.app.addressBar.copyLinkShortcutTooltip', key)
      }
      data-copied={copied}
      onClick={() => {
        const text = client.getState().nav?.copy_url ?? '';
        if (text !== '') copyToClipboard(text);
        copy();
      }}
    >
      {copied ? <CheckIcon /> : <LinkIcon />}
    </button>
  );
}

/**
 * Reader View's button (Mac SideAddressBar.swift:83-106): a
 * click is the toggle of the menu row and Ctrl+Alt+R (:602-606), for the
 * active tab; the client decides. The tooltip names the user's key for it when it has one (Mac
 * draws the title and the keycaps of the command's key, :95-100, CommandShortcutTooltipContent.
 * swift:9-30; here the key follows the title in brackets). No "open" look: Mac's button has no state.
 * A left press takes no keyboard from the web page, as Mac's NSView button
 * takes no first responder: the reader that opens has it, and the page has
 * it again after a close (press-keyboard.ts, as the extension icons).
 */
function ReaderButton({ client }: { readonly client: ClientStore }) {
  const key = useSyncExternalStore(
    client.subscribe,
    () => client.getState().shortcut_keys?.reader_view ?? '',
  );
  return (
    <button
      type="button"
      className="address-control"
      aria-label={t('sidebar.addressBar.readerViewButtonTooltip')}
      title={
        key === ''
          ? t('sidebar.addressBar.readerViewButtonTooltip')
          : t('linux.app.addressBar.readerViewShortcutTooltip', key)
      }
      onMouseDown={(event) => {
        if (event.button === 0) keepPageKeyboard(client, event.nativeEvent, { left: true });
      }}
      onClick={() => {
        client.send({ type: 'reader_toggle' });
      }}
    >
      <ReaderIcon />
    </button>
  );
}

/** A DOMRect as the protocol's integer box. */
function boxOf(rect: DOMRect) {
  const x = Math.max(0, Math.round(rect.left));
  const y = Math.max(0, Math.round(rect.top));
  return {
    x,
    y,
    width: Math.max(0, Math.round(rect.right) - x),
    height: Math.max(0, Math.round(rect.bottom) - y),
  };
}

/**
 * A pinned extension's button, in the address row and in the row above the
 * pinned tabs, which size it by `className` (Mac SideAddressBar.swift:517-586
 * and PinnedExtensionItem.swift:100-190): the 16 square icon, the name as
 * tooltip, the badge as a pill straddling the icon's lower right
 * (HeaderExtensionsView.swift:18-31, :84-93; none for an empty text), the
 * puzzle piece without an icon (ExtensionManager.swift:567-570), the icon
 * greyed for a grayed action (ExtensionManager.swift:567-573).
 * A click asks the client to run the action under the button; a right press
 * asks for the action's context menu. Where the menu opens
 * is the place's: the address row's at the icon's lower left corner
 * (SideAddressBar.swift:553-565, :621-631), the row above the pinned tabs'
 * at the pointer (PinnedTabViewController.swift:1124-1131). A press focuses
 * no button, and a left one gives the web page its keyboard back as the right
 * and middle ones do (press-keyboard.ts): the client decides what the click
 * does. A `draggable` one leaves the press to the browser, which starts a drag
 * only then and gives the button the focus: its row takes that away.
 */
export function ExtensionButton({
  client,
  item,
  className = 'address-control',
  menuAt = 'below',
  draggable = false,
  hidden = false,
  onMouseDown,
}: {
  readonly client: ClientStore;
  readonly item: ExtensionItem;
  readonly className?: string;
  readonly menuAt?: 'below' | 'pointer';
  readonly draggable?: boolean;
  /** Its slot is empty: it is being dragged. */
  readonly hidden?: boolean;
  readonly onMouseDown?: (event: React.MouseEvent) => void;
}) {
  const menuPoint = (event: React.MouseEvent<HTMLButtonElement>) => {
    if (menuAt === 'pointer') {
      return {
        x: Math.max(0, Math.round(event.clientX)),
        y: Math.max(0, Math.round(event.clientY)),
      };
    }
    const box = boxOf(event.currentTarget.getBoundingClientRect());
    return { x: box.x, y: box.y + box.height };
  };
  return (
    <button
      type="button"
      className={`${className} extension-action`}
      aria-label={item.name}
      title={item.name}
      data-grayscale={item.grayscale}
      data-extension-id={item.id}
      draggable={draggable}
      style={hidden ? { opacity: 0 } : undefined}
      onMouseDown={(event) => {
        if (event.button === 0) {
          if (!draggable) event.preventDefault();
          keepPageKeyboard(client, event.nativeEvent, { left: true });
        }
        onMouseDown?.(event);
      }}
      onClick={(event) => {
        const menu = menuPoint(event);
        client.send({
          type: 'extension_action',
          extension: item.id,
          ...boxOf(event.currentTarget.getBoundingClientRect()),
          menu_x: menu.x,
          menu_y: menu.y,
        });
      }}
      onContextMenu={(event) => {
        event.preventDefault();
        client.send({ type: 'extension_context', extension: item.id, ...menuPoint(event) });
      }}
    >
      <span className="extension-face">
        {item.icon === '' ? (
          <PuzzleIcon />
        ) : (
          <img className="extension-icon" src={item.icon} alt="" draggable={false} />
        )}
        {item.badge_text !== '' && (
          <span
            className="extension-badge"
            style={{
              backgroundColor: badgeColour(item.badge_background),
              color: badgeColour(item.badge_text_color),
            }}
          >
            {item.badge_text}
          </span>
        )}
      </span>
    </button>
  );
}

/**
 * The pinned extensions' icons in the address row, which a drag reorders. None
 * can be dragged in an Incognito window or Space, nor one pinned by policy, and
 * those stay at the end (Mac SideAddressBar.swift:619, ExtensionManager.swift:135-141,
 * :475).
 */
function ExtensionIcons({
  client,
  onDragging,
}: {
  readonly client: ClientStore;
  readonly onDragging: (dragging: boolean) => void;
}) {
  const extensions = useSyncExternalStore(client.subscribe, () => client.getState().extensions);
  const incognito = useSyncExternalStore(client.subscribe, () => {
    const { window, spaces } = client.getState();
    const current = spaces?.items.find((space) => space.id === spaces.current);
    return window?.mode === 'incognito' || current?.kind === 'incognito';
  });
  const group = useRef<HTMLDivElement>(null);
  const { pinned, hidden } = useExtensionDrag({ client, group, extensions, onDragging });
  const reorders = !incognito && forcePinnedLast(pinned);
  return (
    <div ref={group} className="extension-icons">
      {pinned
        .filter((item) => item.visible)
        .map((item) => (
          <ExtensionButton
            key={item.id}
            client={client}
            item={item}
            draggable={reorders && !item.force_pinned}
            hidden={item.id === hidden}
          />
        ))}
    </div>
  );
}

/**
 * The controls at the address bar's right end (Mac
 * SideAddressBar.swift:700-726), a sibling of the address button. Shown only
 * while the pointer is inside the sidebar (SidebarViewController.swift:654-676,
 * SidebarHeaderView.swift:316-318); while not shown the row takes no pointer
 * input and Tab skips it. Not shown while the window shows its placeholder
 * (SideAddressBar.swift:309-325: there is no tab to act on).
 */
export function AddressControls({
  client,
  moved,
  balanced = false,
}: {
  readonly client: ClientStore;
  /** The pinned icons are in the row above the pinned tabs. */
  readonly moved: boolean;
  /**
   * The Balanced layout's web header bar: the controls show while the pointer is on
   * the bar (Mac WebContentAddressBar.swift:287-289, :484-485, :538-539), not in the sidebar.
   */
  readonly balanced?: boolean;
}) {
  const placeholder = useSyncExternalStore(
    client.subscribe,
    () => client.getState().placeholder?.active === true,
  );
  const row = useRef<HTMLDivElement>(null);
  const [pointerInside, setPointerInside] = useState(false);
  // The client's popup under the row's last button is open:
  // its page covers part of the sidebar, so the pointer "leaves" it.
  const [popupOpen, setPopupOpen] = useState(false);
  useEffect(
    () =>
      client.subscribeEvents((event) => {
        if (event.type === 'extensions_popup') setPopupOpen(event.open);
      }),
    [client],
  );
  // The Balanced site menu is open (the client's `site_menu_open`): the controls stay shown
  // and the button keeps its fill (Mac WebContentAddressBar.swift:241-245, :538).
  const [siteMenuOpen, setSiteMenuOpen] = useState(false);
  useEffect(
    () =>
      client.subscribeEvents((event) => {
        if (event.type === 'site_menu_open') setSiteMenuOpen(event.open);
      }),
    [client],
  );
  // From the keyboard only: the focus of a press on an icon that can be dragged does not count.
  const [focusInside, setFocusInside] = useState(false);
  // An icon of the row is dragged: the browser says at the start that the pointer left the page,
  // and a row that is not shown takes no drop.
  const [dragging, setDragging] = useState(false);

  // Listeners, not React props: the row itself is not a control.
  useEffect(() => {
    const element = row.current;
    // The bar itself in Balanced; the sidebar in Performance (Mac SidebarViewController.swift:654-676).
    const scope = balanced ? element?.parentElement : element?.closest('.sidebar');
    if (!element || !scope) return;
    const enter = () => {
      setPointerInside(true);
    };
    const leave = () => {
      setPointerInside(false);
    };
    // A press focuses no control (the focus would keep the row shown), and a
    // right or middle one leaves the web page the keyboard. Only a left one on
    // an icon that can be dragged is the browser's: it starts no drag otherwise.
    const press = (event: MouseEvent) => {
      const dragged =
        event.button === 0 &&
        event.target instanceof Element &&
        event.target.closest('.extension-action[draggable="true"]');
      if (!dragged) event.preventDefault();
      keepPageKeyboard(client, event);
    };
    // The focus such a press gives the icon does not count and goes when the
    // press is over, not before: Blink drops a press whose focus moves on while
    // it is being set.
    const byKeyboard = (target: Element) => target.matches(':focus-visible');
    const pressOver = () => {
      const focused = document.activeElement;
      if (focused instanceof HTMLElement && element.contains(focused) && !byKeyboard(focused)) {
        focused.blur();
      }
    };
    const focusIn = (event: FocusEvent) => {
      if (event.target instanceof Element && byKeyboard(event.target)) setFocusInside(true);
    };
    const focusOut = (event: FocusEvent) => {
      const next = event.relatedTarget;
      if (!(next instanceof Node && element.contains(next))) setFocusInside(false);
    };
    scope.addEventListener('pointerenter', enter);
    scope.addEventListener('pointerleave', leave);
    element.addEventListener('mousedown', press);
    element.addEventListener('focusin', focusIn);
    element.addEventListener('focusout', focusOut);
    window.addEventListener('pointerup', pressOver);
    window.addEventListener('pointercancel', pressOver);
    return () => {
      scope.removeEventListener('pointerenter', enter);
      scope.removeEventListener('pointerleave', leave);
      element.removeEventListener('mousedown', press);
      element.removeEventListener('focusin', focusIn);
      element.removeEventListener('focusout', focusOut);
      window.removeEventListener('pointerup', pressOver);
      window.removeEventListener('pointercancel', pressOver);
    };
  }, [client, balanced]);

  // Shown only while the client judges the active tab readable (Mac
  // SideAddressBar.swift:608-617; the placeholder hides the whole row).
  const readable = useSyncExternalStore(
    client.subscribe,
    () => client.getState().nav?.reader === true,
  );
  const pinnedShown = useShownPinned(client);
  // Balanced: the icons and the Extensions button are at the web header's right end
  // (HeaderTrailing.tsx), the bar keeps Reader View and Copy Link (Mac WebContentAddressBar).
  const extensions = moved || balanced ? [] : pinnedShown;
  // How many extensions the window's list has (data-extension-count, for the
  // real-binary check).
  const listed = useSyncExternalStore(
    client.subscribe,
    () => client.getState().extensions?.items.length ?? 0,
  );
  // The address text fades before the controls (shell.css): the extension
  // icons shown, the Reader View button (its room
  // comes from the text) and Balanced's site menu button each move it by one button.
  const extraButtons = extensions.length + (readable ? 1 : 0) + (balanced ? 1 : 0);
  useLayoutEffect(() => {
    row.current?.parentElement?.style.setProperty('--address-extensions', String(extraButtons));
  }, [extraButtons]);

  // The focus is a Linux addition, for the keyboard.
  const shown =
    !placeholder && (pointerInside || focusInside || popupOpen || siteMenuOpen || dragging);
  return (
    <div
      ref={row}
      className="address-controls"
      data-shown={shown}
      data-extension-count={listed}
      inert={!shown}
    >
      {extensions.length > 0 && <ExtensionIcons client={client} onDragging={setDragging} />}
      {readable && <ReaderButton client={client} />}
      <CopyLinkButton client={client} />
      {balanced && <SiteMenuButton client={client} open={siteMenuOpen} />}
      {!balanced && <ExtensionsMenuButton client={client} shown={shown} />}
    </div>
  );
}

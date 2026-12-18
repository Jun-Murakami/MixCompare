// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { Button } from '@mui/material';
import type { RemoteInfo } from '../hooks/useRemote';

/** ヘッダーの Remote ボタン: 押すと ON/OFF。接続中は primary、ハブ待ちは secondary（amber）。 */
export function RemoteButton({ info, onToggle }: { info: RemoteInfo; onToggle: () => void }) {
  if (!info.available) return null;
  const color = info.connected ? 'primary' : 'secondary';
  return (
    <Button
      size='small'
      variant={info.enabled ? 'contained' : 'outlined'}
      color={info.enabled ? color : 'inherit'}
      onClick={onToggle}
      title={`JmRemote: ${info.status}`}
      sx={{
        mr: 1,
        minWidth: 0,
        px: 1,
        py: 0.15,
        fontSize: '0.68rem',
        lineHeight: 1.4,
        ...(info.enabled ? {} : { color: 'text.secondary', borderColor: 'rgba(255,255,255,0.2)' }),
      }}
    >
      {info.connected ? 'Remote: ON' : info.enabled ? 'Remote: Waiting' : 'Remote'}
    </Button>
  );
}

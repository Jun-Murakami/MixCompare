// SPDX-License-Identifier: AGPL-3.0-or-later
// Copyright (C) 2026 Jun Murakami
import { juceBridge } from '../bridge/juce';
import type { MeterLevels, MeterUpdateData } from '../types';

// ============================================================================
// VUMeter のライブ値（バーのレベルとホールド値）を React の state にせず持つ小さな外部ストア。
//  - meterUpdate（20–60Hz）ごとにレベルを差し替え、ホールド（最大値）もその場で更新する（取りこぼしなし）。
//  - バーは rAF ごとに subscribeFrame の購読者（各 MeterBar のキャンバス描画）を呼んで描く。React は再レンダしない。
//  - ホールドの数値表示は subscribeText を useSyncExternalStore で購読し、表示文字列が変わったときだけ再レンダする。
// かつてはレベルとホールドを VUMeter の state に置いていたため、meterUpdate のたびに VUMeter 全体
// （両フェーダー・目盛り・モードボタン）が再レンダしていた。
// ============================================================================

export const MIN_DB = -60; // 表示下限（dBFS）

// dB を表示範囲 [MIN_DB, 0] にクランプする純粋関数
export const clampDb = (db: number): number => Math.max(MIN_DB, Math.min(0, db));

export type MeterSide = 'host' | 'playlist';
export type HoldPair = { left: number; right: number };

type Listener = () => void;
type MeterSource = NonNullable<MeterUpdateData['host']>;

// 1 フレーム分のレベル（表示モードに応じて L/R に入れる値を選ぶ）
const levelsFromFrame = (src: MeterSource, meteringMode: number | undefined): MeterLevels => {
  if (meteringMode === 2 && src.momentary !== undefined) {
    return {
      left: src.momentary ?? -60,
      right: src.momentary ?? -60,
      truePeakLeft: src.truePeakLeft,
      truePeakRight: src.truePeakRight,
      momentary: src.momentary,
      momentaryHold: src.momentaryHold,
    };
  }
  if (meteringMode === 0) {
    return {
      left: src.truePeakLeft ?? -60,
      right: src.truePeakRight ?? -60,
      truePeakLeft: src.truePeakLeft,
      truePeakRight: src.truePeakRight,
    };
  }
  return {
    left: src.rmsLeft ?? -60,
    right: src.rmsRight ?? -60,
    truePeakLeft: src.truePeakLeft,
    truePeakRight: src.truePeakRight,
  };
};

export class MeterFeed {
  private levels: Record<MeterSide, MeterLevels> = {
    host: { left: -60, right: -60 },
    playlist: { left: -60, right: -60 },
  };
  // HOST・PLAYLIST それぞれの L/R 保持値（ピークホールド）
  private holds: Record<MeterSide, HoldPair> = {
    host: { left: MIN_DB, right: MIN_DB },
    playlist: { left: MIN_DB, right: MIN_DB },
  };
  private readonly frameListeners = new Set<Listener>();
  private readonly textListeners = new Set<Listener>();
  private rafId: number | null = null;
  private textDirty = false;

  getLevels(side: MeterSide): MeterLevels {
    return this.levels[side];
  }

  getHold(side: MeterSide): HoldPair {
    return this.holds[side];
  }

  /** バーの描画を購読する。meterUpdate が届いたフレームの rAF で呼ばれる。 */
  subscribeFrame = (listener: Listener): (() => void) => {
    this.frameListeners.add(listener);
    return () => {
      this.frameListeners.delete(listener);
    };
  };

  /** ホールド表示の値（L/R のホールドと Momentary ホールド）の変化を購読する（useSyncExternalStore 用）。 */
  subscribeText = (listener: Listener): (() => void) => {
    this.textListeners.add(listener);
    return () => {
      this.textListeners.delete(listener);
    };
  };

  /** ホールドを -∞（MIN_DB）へ戻す（LR 同時）。表示は即時に更新する。 */
  resetHold(side: MeterSide): void {
    this.holds[side] = { left: MIN_DB, right: MIN_DB };
    this.textDirty = false;
    this.textListeners.forEach((fn) => fn());
  }

  /**
   * meterUpdate を購読する（VUMeter の effect から呼ぶ）。onMode には各フレームの meteringMode を渡す。
   * 戻り値で購読を解除する。
   */
  connect(onMode: (meteringMode: number) => void): () => void {
    const id = juceBridge.addEventListener('meterUpdate', (data: unknown) => {
      const m = data as MeterUpdateData;
      if (typeof m.meteringMode === 'number') onMode(m.meteringMode);
      if (m.host) this.applyLevels('host', levelsFromFrame(m.host, m.meteringMode));
      if (m.playlist) this.applyLevels('playlist', levelsFromFrame(m.playlist, m.meteringMode));
      if (this.rafId === null) this.rafId = requestAnimationFrame(this.flush);
    });
    return () => {
      juceBridge.removeEventListener(id);
      if (this.rafId !== null) cancelAnimationFrame(this.rafId);
      this.rafId = null;
    };
  }

  // レベルを差し替え、ピークホールド（max）を同じ箇所で更新する
  private applyLevels(side: MeterSide, next: MeterLevels): void {
    if (next.momentaryHold !== this.levels[side].momentaryHold) this.textDirty = true;
    this.levels[side] = next;
    const hold = this.holds[side];
    const left = Math.max(hold.left, clampDb(next.left));
    const right = Math.max(hold.right, clampDb(next.right));
    if (left === hold.left && right === hold.right) return;
    this.holds[side] = { left, right };
    this.textDirty = true;
  }

  private flush = (): void => {
    this.rafId = null;
    this.frameListeners.forEach((fn) => fn());
    if (!this.textDirty) return;
    this.textDirty = false;
    this.textListeners.forEach((fn) => fn());
  };
}

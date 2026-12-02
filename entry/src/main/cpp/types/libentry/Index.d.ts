export interface AquariumApi {
  /** Feed the school at a position in normalized screen space (0..1). */
  feedAt(nx: number, ny: number): void;
  /** Scatter a handful of pellets at a random spot near the surface. */
  feedRandom(): void;
  /** Toggle the day / night lighting state of the tank. */
  setNight(night: boolean): void;
}

declare const aquarium: AquariumApi;

export default aquarium;

/**
 * The lands that are real, cut from surveys (`tools/realLand.ts`), each a game on a page of its own in a folder of its own: the Lyngen Alps (asked:
 * "i'd like to have lyngen alps based fork for my horse mountain game") and Senja (asked: "similar environment as lyngen for the island
 * of Senja also in northern norway"). What holds of the one holds of the other wherever the game asks whether its land is one of these.
 */
export interface RealLand {
  /** Its name in the menu, and what is said of it there. */
  label: string; title: string;
  /** Its runs, each a slice beside its page. */
  runs: { id: string; label: string; where: string; title: string; detail: string }[];
  /** Its second map: of all of it. */
  whole: string;
}
export const REAL_LANDS: Record<string, RealLand> = {
  lyngen: {
    label: 'Lyngen Alps', title: 'Real land: from the summit of Rørnestinden to Lyngseidet, by the fjord, in the far north of Norway', whole: 'The whole peninsula',
    runs: [{ id: 'lyngen', label: 'Rørnestinden', where: 'above Lyngseidet', title: 'From the summit of Rørnestinden along its ridge, down into the bowl under it and out through the birch woods to Lyngseidet, by the fjord', detail: '4.6 km from the summit to the fjord, falling 1,000 m' }],
  },
  senja: {
    label: 'Senja', title: 'Real land: from Keipen to the shore of Øyfjorden, on an island off the north of Norway, with all of the island to roam', whole: 'The whole island',
    runs: [{ id: 'senja', label: 'Keipen', where: 'above Øyfjorden', title: 'From beside the summit of Keipen, straight down into the bowl north of it, then out through the birches to the shore of Øyfjorden, where no road comes', detail: '3.7 km from the summit to the fjord, falling 900 m' }],
  },
};
export const isReal = (world: string): boolean => Object.hasOwn(REAL_LANDS, world);

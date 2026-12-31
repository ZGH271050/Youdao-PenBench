declare module "penbench" {
  // sample, tap, foreground exit, enter
  export default function render(buffer: ArrayBuffer | null, action: 0 | 1 | 2 | 3, x: number, y: number): number
}


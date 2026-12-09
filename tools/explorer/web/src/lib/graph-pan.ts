const MIDDLE_BUTTON = 1;
const MIDDLE_BUTTON_MASK = 4;
const PANNING_CLASS = 'graph-middle-panning';

/**
 * Pans a view (a Cytoscape graph, a scrolling diagram) while the middle mouse button is held and
 * dragged anywhere in it: `panBy` gets the pointer movement in pixels. The press is kept from the
 * view's own handlers and from the browser (auto-scroll, paste), and the pointer is captured so a
 * drag that leaves the view keeps panning until release. Returns a function that removes the
 * listeners.
 */
export function attachMiddleButtonPan(
  container: HTMLElement,
  panBy: (dx: number, dy: number) => void
): () => void {
  let pointerId: number | null = null;
  let lastX = 0;
  let lastY = 0;

  function endPan() {
    if (pointerId === null) return;
    if (container.hasPointerCapture(pointerId)) container.releasePointerCapture(pointerId);
    pointerId = null;
    container.classList.remove(PANNING_CLASS);
  }

  function onPointerDown(e: PointerEvent) {
    if (e.pointerType !== 'mouse' || e.button !== MIDDLE_BUTTON) return;
    e.preventDefault();
    e.stopPropagation();
    endPan();
    pointerId = e.pointerId;
    lastX = e.clientX;
    lastY = e.clientY;
    container.setPointerCapture(e.pointerId);
    container.classList.add(PANNING_CLASS);
  }

  function onPointerMove(e: PointerEvent) {
    if (e.pointerId !== pointerId) return;
    if ((e.buttons & MIDDLE_BUTTON_MASK) === 0) {
      endPan();
      return;
    }
    e.preventDefault();
    const dx = e.clientX - lastX;
    const dy = e.clientY - lastY;
    lastX = e.clientX;
    lastY = e.clientY;
    if (dx !== 0 || dy !== 0) panBy(dx, dy);
  }

  function onPointerUp(e: PointerEvent) {
    if (e.pointerId !== pointerId) return;
    e.preventDefault();
    endPan();
  }

  // Compatibility mouse events of the middle button: the view (Cytoscape) would take the press
  // as a gesture of its own, and the browser would start auto-scroll or paste.
  function onMiddleMouse(e: MouseEvent) {
    if (e.button !== MIDDLE_BUTTON) return;
    e.preventDefault();
    e.stopPropagation();
  }

  const capture = { capture: true };
  container.addEventListener('pointerdown', onPointerDown, capture);
  container.addEventListener('pointermove', onPointerMove, capture);
  container.addEventListener('pointerup', onPointerUp, capture);
  container.addEventListener('pointercancel', endPan, capture);
  container.addEventListener('lostpointercapture', endPan);
  container.addEventListener('mousedown', onMiddleMouse, capture);
  container.addEventListener('mouseup', onMiddleMouse, capture);
  container.addEventListener('auxclick', onMiddleMouse, capture);

  return () => {
    endPan();
    container.removeEventListener('pointerdown', onPointerDown, capture);
    container.removeEventListener('pointermove', onPointerMove, capture);
    container.removeEventListener('pointerup', onPointerUp, capture);
    container.removeEventListener('pointercancel', endPan, capture);
    container.removeEventListener('lostpointercapture', endPan);
    container.removeEventListener('mousedown', onMiddleMouse, capture);
    container.removeEventListener('mouseup', onMiddleMouse, capture);
    container.removeEventListener('auxclick', onMiddleMouse, capture);
  };
}

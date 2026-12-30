// Opens the live launcher in the stage. The WebAssembly bundle and its driver are fetched only
// after the visitor presses the key, and a browser without WebGPU gets a plain message instead.
const noGpu = 'This browser can’t run the Orlok launcher because WebGPU isn’t available.'

function unavailable(stage, message) {
  const slot = stage.querySelector('[data-stage-launcher]')
  const note = stage.querySelector('[data-stage-fallback]')
  const hint = stage.querySelector('.stage-hint')
  if (slot) slot.hidden = true
  if (hint) hint.hidden = true
  if (note) {
    note.textContent = message
    note.hidden = false
    note.focus({ preventScroll: true })
  }
  for (const button of stage.querySelectorAll('[data-view]')) button.disabled = true
  return { focus() {} }
}

/** Starts the launcher in `stage`, returning a handle whose `focus` puts the caret back. */
export async function openStage(stage) {
  if (!navigator.gpu || typeof WebAssembly !== 'object') return unavailable(stage, noGpu)
  try {
    const adapter = await navigator.gpu.requestAdapter()
    if (!adapter) return unavailable(stage, noGpu)
    const { boot } = await import('./try.js')
    return await boot({
      stage,
      adapter,
      lost(error) {
        console.error(error)
        unavailable(stage, 'The launcher stopped. Reload the page to try again.')
      },
    })
  } catch (error) {
    console.error(error)
    return unavailable(stage, 'The launcher couldn’t load in this browser. Try reloading the page.')
  }
}

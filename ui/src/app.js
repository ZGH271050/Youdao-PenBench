class App extends $falcon.App {
  onLaunch(options) {
    super.onLaunch(options)
    $falcon.useDefaultBasePageClass(BenchPage)
  }
  onShow() {
    super.onShow()
    $falcon.trigger('bench.visible', {visible: true})
  }
  onHide() {
    super.onHide()
    $falcon.trigger('bench.visible', {visible: false})
  }
  onDestroy() {
    $falcon.trigger('bench.visible', {visible: false})
    super.onDestroy()
  }
}
class BenchPage extends $falcon.Page {
  onShow() {
    super.onShow()
    if (this.$root && this.$root.wake) this.$root.wake()
  }
  onHide() {
    if (this.$root && this.$root.pause) this.$root.pause()
    super.onHide()
  }
  onUnload() {
    if (this.$root && this.$root.release) this.$root.release()
    super.onUnload()
  }
}
globalThis.window = {requestAnimationFrame, cancelAnimationFrame}
globalThis.process = {env: {NODE_ENV: 'production'}}
export default App


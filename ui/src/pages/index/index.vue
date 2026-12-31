<template>
  <div class="root">
    <canvas ref="canvas" :width="560" :height="170" class="screen"></canvas>
    <div class="screen" @touchstart="press" @touchcancel="cancel" @touchend="lift"></div>
    <text v-if="failed" class="error">跑分模块加载失败，请退出重试</text>
  </div>
</template>
<style scoped>
.root { width: 560px; height: 170px; position: relative; background-color: #0b111a; overflow: hidden; }
.screen { width: 560px; height: 170px; position: absolute; left: 0; top: 0; }
.error { position: absolute; left: 20px; top: 60px; font-size: 18px; color: #f3f7fc; }
</style>
<script>
import render from 'penbench'
let ctx, image, timer, start, listener, active = false, generation = 0
function point(e) {
  const t = e && e.changedTouches && e.changedTouches[0]
  if (!t) return null
  return [Math.round(t.pageX == null ? t.clientX : t.pageX), Math.round(t.pageY == null ? t.clientY : t.pageY)]
}
export default {
  data() {return {failed:false}},
  mounted() {
    listener = e => {
      const event = e && (e.data || e)
      if (event && event.visible === false) this.pause()
      if (event && event.visible === true) this.wake()
    }
    $falcon.on('bench.visible',listener)
    this.wake()
  },
  methods: {
    paint(cmd,x,y) {
      if (!active) return
      if (timer != null) clearTimeout(timer)
      timer = null
      try {
        const back = render(image.data.buffer,cmd,x||0,y||0)
        if (back === 1) {
          this.pause()
          $falcon.closeApp()
          return
        }
        if (back !== 6 && back !== 10 && back !== 18) ctx.putImageData(image,0,0)
        this.failed = false
        if (back) {
          const token = generation
          const delay = (back & 16) ? 100 : (back & 8) ? 1000 : cmd===1 ? 35 : back===2 ? 8 : 1
          timer = setTimeout(()=>{if(active && token === generation) this.paint(0)},delay)
        }
      } catch(e) {
        console.warn('[PenBench] '+e)
        this.failed = true
        this.pause()
      }
    },
    wake() {
      if (active || !this.$refs.canvas) return
      try {
        ctx = globalThis.createCanvasContext(this.$refs.canvas)
        image = ctx.getImageData(0,0,560,170)
        active = true
        this.paint(3)
      } catch(e) { this.failed=true }
    },
    pause() {
      if (timer != null) clearTimeout(timer)
      timer = null
      if (active) render(null,2,0,0)
      generation++
      active=false
      start=null
    },
    release() {
      this.pause()
      if(listener) $falcon.off('bench.visible',listener)
      listener=ctx=image=null
    },
    press(e) { start=point(e) },
    cancel() { start=null },
    lift(e) {
      const end=point(e), p=start
      start=null
      if(p && end && Math.abs(end[0]-p[0])<22 && Math.abs(end[1]-p[1])<22)
        this.paint(1,p[0],p[1])
    }
  }
}
</script>

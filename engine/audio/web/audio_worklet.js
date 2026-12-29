// The two AudioWorklet processors of audio_web.js, which holds this text and loads it from a Blob: no second file to ship. They run
// on the browser's audio thread; blocks of interleaved floats go through the port, without shared memory (plan F17 Task 13).
// No backquote and no dollar brace in this file, and no line that starts with a number sign.

// Plays what comes. It asks for frames as long as "target" of them are not queued or on their way.
class EngAudioOut extends AudioWorkletProcessor {
  constructor({ processorOptions: { target } }) {
    super();
    this.target = target;
    this.blocks = [];
    this.at = 0; // the next sample of blocks[0]
    this.queued = 0; // frames
    this.asked = 0;
    this.started = false; // from the first block on, silence is a gap
    this.dry = false;
    this.gaps = 0;
    this.open = true;
    this.port.onmessage = ({ data }) => {
      if (!data) {
        this.open = false;
        return;
      }
      this.blocks.push(data.samples);
      this.queued += data.frames;
      this.asked -= data.frames;
      this.started = true;
    };
  }
  process(inputs, [out]) {
    const frames = out[0].length, channels = out.length;
    let done = 0;
    while (done < frames && this.blocks.length > 0) {
      const block = this.blocks[0];
      const count = Math.min(frames - done, (block.length - this.at) / channels);
      for (let c = 0; c < channels; ++c) {
        for (let i = 0, from = this.at + c; i < count; ++i, from += channels) out[c][done + i] = block[from];
      }
      done += count;
      this.at += count * channels;
      if (this.at === block.length) {
        this.blocks.shift();
        this.at = 0;
      }
    }
    this.queued -= done;
    if (done < frames && this.started && !this.dry) this.port.postMessage({ gaps: ++this.gaps }); // the rest of "out" is silent
    this.dry = done < frames;
    const need = this.target - this.queued - this.asked;
    if (need >= 512) {
      this.asked += need;
      this.port.postMessage({ need });
    }
    return this.open;
  }
}

// Sends what the microphone gives, 512 frames at a time.
class EngAudioIn extends AudioWorkletProcessor {
  constructor({ channelCount }) {
    super();
    this.channels = channelCount;
    this.open = true;
    this.fresh();
    this.port.onmessage = () => { this.open = false; };
  }
  fresh() {
    this.block = new Float32Array(512 * this.channels);
    this.filled = 0; // samples
  }
  process([input]) {
    if (input.length === 0) return this.open; // the source is not connected
    for (let i = 0; i < input[0].length; ++i) {
      for (let c = 0; c < this.channels; ++c) this.block[this.filled++] = input[c][i];
      if (this.filled === this.block.length) {
        this.port.postMessage(this.block, [this.block.buffer]);
        this.fresh();
      }
    }
    return this.open;
  }
}

registerProcessor('eng-audio-out', EngAudioOut);
registerProcessor('eng-audio-in', EngAudioIn);

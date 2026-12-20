# The voices and their engine

`ort.wasm.min.mjs` and `ort-wasm-simd-threaded.mjs` are Microsoft's, unchanged, from ONNX Runtime Web 1.31.1
(https://github.com/microsoft/onnxruntime, npm package `onnxruntime-web`). They are under the MIT License, below. The
engine itself (`ort-wasm-simd-threaded.wasm`, the same licence) isn't shipped: Hermod fetches it with the first voice.

`voices.txt` lists voices of the Piper project (https://huggingface.co/rhasspy/piper-voices). Hermod doesn't ship them
either, and fetches one when the user asks for it. Each line has the voice's licence and where its recordings come from;
only voices that anyone may use for anything are in it. The other files in this folder are Hermod's own (Apache License 2.0).

MIT License

Copyright (c) Microsoft Corporation

Permission is hereby granted, free of charge, to any person obtaining a copy
of this software and associated documentation files (the "Software"), to deal
in the Software without restriction, including without limitation the rights
to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
copies of the Software, and to permit persons to whom the Software is
furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all
copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
SOFTWARE.

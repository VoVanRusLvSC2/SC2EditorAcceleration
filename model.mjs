import { pathToFileURL } from 'node:url';
import { join } from 'node:path';

const assets = join(process.argv[2], 'dist/modules/assets');
const load = name => import(pathToFileURL(join(assets, name + '.js')));
const { readM3Geometry } = await load('m3');
const { measureGeometry } = await load('measurement');
const { modelSheetPng } = await load('measurementRender');
const chunks = [];
for await (const chunk of process.stdin) chunks.push(chunk);
const geometry = readM3Geometry(Buffer.concat(chunks));
const transform = { scale: [1, 1, 1], rotation: 0, position: [0, 0, 0] };
const model = { geometry, transform, measurement: measureGeometry(geometry, transform), file: 'M3' };
const result = await modelSheetPng([{id:'M3', model}], {columns:1});
process.stdout.write(result.bytes);

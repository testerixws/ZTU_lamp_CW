// Run from the isolated npm fixture with the converter copied next to this file.
import assert from 'node:assert/strict';
import {prepareDefinition} from 'zigbee-herdsman-converters';
import def from './ZTU_Switch_2key.mjs';

const model = prepareDefinition(def);
assert.deepEqual(model.endpoint(), {left:1,right:2,key_left:3,key_right:4});
const properties = model.exposes.flatMap(e => e.features?.map(f=>f.property) ?? [e.property]);
const bindings = [], reports = [], writes = [], reads = [];
const device = {getEndpoint: ID => ({ID,
    bind: async () => bindings.push(ID),
    configureReporting: async () => reports.push(ID),
    read: async (_,attrs) => reads.push([ID,attrs]),
    write: async (_,attrs) => writes.push([ID,attrs]),
})};
await def.configure(device,{});
assert.deepEqual(bindings,[1,2]);
assert.deepEqual(reports,[1,2]);
assert.equal(reads.length,4);
const convert = def.fromZigbee[0].convert;
for(const [ID,name] of [[1,'left'],[2,'right']]) {
    const endpoint = device.getEndpoint(ID);
    for(const key of ['state','power_on_behavior','operation_mode']) assert.ok(properties.includes(key+'_'+name),key);
    for(const [i,g] of ['double','triple','long_press','single'].entries()) {
        const data = {0xf103:i+1};
        assert.deepEqual(convert(model,{endpoint,type:'attributeReport',data}),{action:name+'_'+g});
        assert.equal(convert(model,{endpoint,type:'readResponse',data}),undefined);
    }
    for (const [value,mode] of [[0,'normal'],[1,'detached']]) {
        assert.deepEqual(convert(model,{endpoint,type:'readResponse',data:{0xf100:value}}),
            {['operation_mode_'+name]:mode});
        await def.toZigbee[0].convertSet(endpoint,'operation_mode',mode);
        assert.deepEqual(writes.at(-1),[ID,{0xf100:{type:0x10,value}}]);
    }
}
assert.equal(convert(model,{endpoint:{ID:3},type:'attributeReport',data:{0xf103:1}}),undefined);
await assert.rejects(def.toZigbee[0].convertSet(device.getEndpoint(4),'operation_mode','normal'));
console.log('Converter checks passed', properties);

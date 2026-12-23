import {deviceEndpoints, onOff} from 'zigbee-herdsman-converters/lib/modernExtend';
import {presets, access} from 'zigbee-herdsman-converters/lib/exposes';

const channels = ['left', 'right'];
const modeID = 0xf100;
const eventID = 0xf103;
const gestures = ['double', 'triple', 'long_press', 'single'];
const events = {
    cluster: 'genOnOff',
    type: ['attributeReport', 'readResponse'],
    convert: (_model, msg) => {
        const name = channels[msg.endpoint.ID - 1];
        if (!name) return;
        const result = {};
        const mode = msg.data[modeID];
        if ([0, 1, true, false].includes(mode)) {
            result[`operation_mode_${name}`] = mode ? 'detached' : 'normal';
        }
        const code = msg.data[eventID];
        if (msg.type === 'attributeReport' && Number.isInteger(code) && code >= 1 && code <= 4) {
            result.action = `${name}_${gestures[code - 1]}`;
        }
        if (Object.keys(result).length) return result;
    },
};
const modeControl = {
    key: ['operation_mode'],
    endpoints: channels,
    convertSet: async (ep, key, value) => {
        if (![1, 2].includes(ep.ID) || !['normal', 'detached'].includes(value)) {
            throw new Error('Expected normal or detached on EP1 or EP2');
        }
        await ep.write('genOnOff', {[modeID]: {type: 0x10, value: Number(value === 'detached')}});
        return {state: {[key]: value}};
    },
    convertGet: async (ep) => ep.read('genOnOff', [modeID]),
};

export default {
    zigbeeModel: ['ZTU_Switch_2key'],
    model: 'ZTU_Switch_2key',
    vendor: 'DIY',
    description: 'Dual switch with independent detached channels',
    ota: true,
    extend: [
        deviceEndpoints({endpoints: {left: 1, right: 2, key_left: 3, key_right: 4}}),
        onOff({endpointNames: channels, powerOnBehavior: true, configureReporting: false}),
    ],
    exposes: [
        ...channels.map((name, i) => presets.enum('operation_mode', access.ALL, ['normal', 'detached'])
            .withEndpoint(name).withCategory('config')
            .withDescription(`Detached keeps power on and controls the group bound to EP${i + 3}.`)),
        presets.action(channels.flatMap(name => gestures.map(g => `${name}_${g}`))),
    ],
    fromZigbee: [events],
    toZigbee: [modeControl],
    configure: async (device, coordinator) => {
        for (const id of [1, 2]) {
            const ep = device.getEndpoint(id);
            await ep.bind('genOnOff', coordinator);
            await ep.configureReporting('genOnOff', [{
                attribute: 'onOff', minimumReportInterval: 0, maximumReportInterval: 300, reportableChange: 1,
            }]);
            await ep.read('genOnOff', ['onOff', 'startUpOnOff']);
            await ep.read('genOnOff', [modeID]);
        }
    },
};

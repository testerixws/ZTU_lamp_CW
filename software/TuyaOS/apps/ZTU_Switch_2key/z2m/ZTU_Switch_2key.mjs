import {deviceEndpoints, onOff} from 'zigbee-herdsman-converters/lib/modernExtend';
import {presets, access} from 'zigbee-herdsman-converters/lib/exposes';

const channels = ['left', 'right'];
const redID = 0xf101;
const blueID = 0xf104;
const ledModes = ['off', 'normal', 'inverted'];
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
        const red = msg.data[redID];
        if (Number.isInteger(red) && ledModes[red]) result['backlight_mode_' + name] = ledModes[red];
        const blue = msg.data[blueID];
        if (msg.endpoint.ID === 1 && [true, false, 1, 0].includes(blue)) {
            result.blue_backlight = blue ? 'ON' : 'OFF';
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

const redControl = {
    key: ['backlight_mode'],
    endpoints: channels,
    convertSet: async (ep, key, value) => {
        if (![1, 2].includes(ep.ID) || !ledModes.includes(value)) throw new Error('Invalid LED mode or endpoint');
        await ep.write('genOnOff', {[redID]: {type: 0x30, value: ledModes.indexOf(value)}});
        return {state: {[key]: value}};
    },
    convertGet: async (ep) => ep.read('genOnOff', [redID]),
};
const blueControl = {
    key: ['blue_backlight'],
    convertSet: async (_ep, key, value, meta) => {
        if (!['ON', 'OFF'].includes(value)) throw new Error('Expected ON or OFF');
        await meta.device.getEndpoint(1).write('genOnOff', {[blueID]: {type: 0x10, value: Number(value === 'ON')}});
        return {state: {[key]: value}};
    },
    convertGet: async (_ep, _key, meta) => meta.device.getEndpoint(1).read('genOnOff', [blueID]),
};

export default {
    zigbeeModel: ['ZTU_Switch_2key'],
    model: 'ZTU_Switch_2key',
    vendor: 'DIY',
    description: 'Dual switch with independent channel modes and shared blue backlight',
    ota: true,
    meta: {multiEndpointSkip: ['blue_backlight', 'action']},
    extend: [
        deviceEndpoints({endpoints: {left: 1, right: 2, key_left: 3, key_right: 4}}),
        onOff({endpointNames: channels, powerOnBehavior: true, configureReporting: false}),
    ],
    exposes: [
        ...channels.map((name, i) => presets.enum('operation_mode', access.ALL, ['normal', 'detached'])
            .withEndpoint(name).withCategory('config')
            .withDescription(`Detached keeps power on and controls the group bound to EP${i + 3}.`)),
        ...channels.map(name => presets.enum('backlight_mode', access.ALL, ledModes)
            .withEndpoint(name).withCategory('config')
            .withDescription('Red indicator follows the logical channel state in normal mode.')),
        presets.binary('blue_backlight', access.ALL, 'ON', 'OFF').withCategory('config')
            .withDescription('Enable both blue LEDs when both logical channels are off.'),
        presets.action(channels.flatMap(name => gestures.map(g => `${name}_${g}`))),
    ],
    fromZigbee: [events],
    toZigbee: [modeControl, redControl, blueControl],
    configure: async (device, coordinator) => {
        for (const id of [1, 2]) {
            const ep = device.getEndpoint(id);
            await ep.bind('genOnOff', coordinator);
            await ep.configureReporting('genOnOff', [{
                attribute: 'onOff', minimumReportInterval: 0, maximumReportInterval: 300, reportableChange: 1,
            }]);
            await ep.read('genOnOff', ['onOff', 'startUpOnOff']);
            await ep.read('genOnOff', id === 1 ? [modeID, redID, blueID] : [modeID, redID]);
        }
    },
};

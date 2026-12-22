import {enumLookup, identify, onOff} from 'zigbee-herdsman-converters/lib/modernExtend';

import {presets} from 'zigbee-herdsman-converters/lib/exposes';

const gestures = ['double', 'triple', 'long_press', 'single'];
const mode = {ID: 0xf102, type: 0x30};
const keyEvent = {
    cluster: 'genOnOff',
    type: ['attributeReport'],
    convert: (_model, msg) => {
        if (msg.endpoint.ID !== 1) return;
        const code = msg.data[0xf103];
        if (Number.isInteger(code) && code >= 1 && code <= gestures.length) {
            return {action: gestures[code - 1]};
        }
    },
};

const backlight = {ID: 0xf101, type: 0x30}; // ZCL enum8, firmware >= 0.1.5
export default {
    zigbeeModel: ['ZTU_Switch'],
    model: 'ZTU_Switch',
    vendor: 'DIY',
    description: 'ZTU single switch with configurable backlight',
    icon: 'https://www.zigbee2mqtt.io/images/devices/TS0001.png',
    ota: true,
    fromZigbee: [keyEvent],
    exposes: [presets.action(gestures)],
    extend: [
        enumLookup({
            name: 'operation_mode',
            cluster: 'genOnOff',
            attribute: mode,
            lookup: {normal: 0, detached: 1},
            access: 'ALL',
            category: 'config',
            description: 'Detached keeps the relay on. State controls the lamp or group bound to endpoint 2.',
        }),
        identify(),
        onOff({powerOnBehavior: true, configureReporting: false}),
        enumLookup({
            name: 'backlight_mode',
            cluster: 'genOnOff',
            attribute: backlight,
            lookup: {off: 0, normal: 1, inverted: 2},
            access: 'ALL',
            category: 'config',
            description: 'Status LED after pairing. Normal follows logical state, inverted lights when off.',
        }),
    ],
    configure: async (device, coordinatorEndpoint) => {
        const ep = device.getEndpoint(1);
        await ep.bind('genOnOff', coordinatorEndpoint);
        await ep.configureReporting('genOnOff', [{
            attribute: 'onOff', minimumReportInterval: 0, maximumReportInterval: 300, reportableChange: 1,
        }]);
        await ep.read('genOnOff', ['onOff', 'startUpOnOff']);
        await ep.read('genOnOff', [backlight.ID, mode.ID]);
    },
};

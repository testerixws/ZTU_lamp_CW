import {enumLookup, identify, onOff} from 'zigbee-herdsman-converters/lib/modernExtend';

const backlight = {ID: 0xf101, type: 0x30}; // ZCL enum8, firmware >= 0.1.5
export default {
    zigbeeModel: ['ZTU_Switch'],
    model: 'ZTU_Switch',
    vendor: 'DIY',
    description: 'ZTU single switch with configurable backlight',
    icon: 'https://www.zigbee2mqtt.io/images/devices/TS0001_switch_1_gang.png',
    ota: true,
    extend: [
        identify(),
        onOff({powerOnBehavior: true, configureReporting: false}),
        enumLookup({
            name: 'backlight_mode',
            cluster: 'genOnOff',
            attribute: backlight,
            lookup: {off: 0, normal: 1, inverted: 2},
            access: 'ALL',
            category: 'config',
            description: 'Status LED after pairing. Normal follows relay, inverted lights when off.',
        }),
    ],
    configure: async (device, coordinatorEndpoint) => {
        const ep = device.getEndpoint(1);
        await ep.bind('genOnOff', coordinatorEndpoint);
        await ep.configureReporting('genOnOff', [{
            attribute: 'onOff', minimumReportInterval: 0, maximumReportInterval: 300, reportableChange: 1,
        }]);
        await ep.read('genOnOff', ['onOff', 'startUpOnOff']);
        await ep.read('genOnOff', [backlight.ID]);
    },
};

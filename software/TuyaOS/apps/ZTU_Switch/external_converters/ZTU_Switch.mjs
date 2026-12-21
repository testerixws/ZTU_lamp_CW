import {onOff} from 'zigbee-herdsman-converters/lib/modernExtend';

export default {
    zigbeeModel: ['ZTU_Switch'],
    model: 'ZTU_Switch',
    vendor: 'DIY',
    description: 'Single-channel Zigbee switch with a latching relay',
    ota: true,
    extend: [onOff({powerOnBehavior: true, configureReporting: true})],
};

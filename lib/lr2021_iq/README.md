# lr2021_iq

Raw I/Q out of a Semtech LR2021: the device layer of
[lr2021-sdr](https://github.com/SAMS0N1TE/lr2021-sdr) by SAMS0N1TE (MIT, see
LICENSE), used by `src/helpers/sdr`. Only the parts needed to set the chip up
are here; the FIFO is read by `SdrReceiver.cpp` itself.

One change of our own, marked in `lr2021_iq_dev.c`: the front end is calibrated
at the first cell the module accepts.

let eventLoop = require("event_loop");
let gpio = require("gpio");


let led = gpio.get("pc3"); // Équivalent gpio.get(7)
let led2 = gpio.get("pa7"); // Équivalent gpio.get(2)
let pot = gpio.get("pc0"); // Équivalent gpio.get(16)
let button = gpio.get("pc1"); // Équivalent gpio.get(15)
led.init({ direction: "out", outMode: "push_pull" });
pot.init({ direction: "in", inMode: "analog" });
button.init({ direction: "in", pull: "up", inMode: "interrupt", edge: "falling" });


print("Commencing blinking (PC3)");
eventLoop.subscribe(eventLoop.timer("periodic", 1000), function (_, _item, led, state) {
    led.write(state);
    return [led, !state];
}, led, true);


print("Commencing PWM (PA7)");
eventLoop.subscribe(eventLoop.timer("periodic", 10), function (_, _item, led2, state) {
    led2.pwmWrite(10000, state);
    return [led2, (state + 1) % 101];
}, led2, 0);


print("Press the button (PC1)");
eventLoop.subscribe(button.interrupt(), function (_, _item, pot) {
    print("PC0 is at", pot.readAnalog(), "mV");
}, pot);

// Event loop requis pour maintenir programme actif
eventLoop.run();

// Pins PA7=2 PA6=3 PA4=4 PB3=5 ... Réf https://docs.flipper.net/gpio-and-modules#miFsS


// Options out push_pull open_drain in analog digital interrupt event Pull undefined up down

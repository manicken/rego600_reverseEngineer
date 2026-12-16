
window.app.sim = window.app.sim?window.app.sim:{};
 
window.app.sim.frontPanel = { };
// note this is not a persistent setting as it's only used temporarily 
window.app.sim.frontPanel.debugPrintI2C_write = false;
window.app.sim.frontPanel.displayActive = true;
window.app.sim.frontPanel.holdSCL = false;

function init_front_panel(container_id) {
    let container = document.getElementById(container_id);
    container.style.flex = '1';
    container.style.maxWidth = '260px';
    appendH2_from_data_title(container);
    if (container.dataset.title2) { appendH2(container, container.dataset.title2); }
    let led_row_el = appendDiv(container, "row rego-led-row");

    appendOneLedControl(led_row_el, "power", "POWER");
    appendOneLedControl(led_row_el, "pump", "PUMP");
    appendOneLedControl(led_row_el, "addheat", "ADD HEAT");
    appendOneLedControl(led_row_el, "warmwater", "WARM WATER");
    appendOneLedControl(led_row_el, "alarm", "ALARM");
    appendRealFrontPanelButton(container, "Power", 5);
    
    window.app.sim.frontPanel.lcd = new CharLCDSim({container, cgrom:lcd_sim_chargen, rows:4, columns:20/*, pixelsize:1,*/ /*, imageRendering: 'pixelated'*/});
    window.app.sim.frontPanel.lcd.writeString("REGO600", 0, 6);
    window.app.sim.frontPanel.lcd.writeString("simulator", 1, 5);
    window.app.sim.frontPanel.lcd.writeString("using js51", 3, 5);

    let button_row = appendDiv(container, "row rego-button-row");
    appendRealFrontPanelButton(button_row, "Left", 4);
    appendRealFrontPanelButton(button_row, "Middle", 3);
    appendRealFrontPanelButton(button_row, "Right", 2);
    appendBr(container);
    appendBr(container);
    appendButton(container, "Rotate Left").onclick = front_panel_wheel_left;
    appendButton(container, "Rotate Right").onclick = front_panel_wheel_right;
    appendBr(container);
	appendCheckBoxWithLabel(container, {label:"active", state:true}, (val) => {
		window.app.sim.frontPanel.displayActive = val;
	});
    appendBr(container);
	appendCheckBoxWithLabel(container, {label:"hold SCL on read", tooltip:"the panel ACKs a read, then holds SCL low (clock stretching) until unchecked", state:false}, (val) => {
		window.app.sim.frontPanel.holdSCL = val;
	});
    
    init_and_attach_front_panel_to_i2c_bus();

    append_i2c_bridge_ui(container);

}

function init_and_attach_front_panel_to_i2c_bus() {
    i2cBus.attach(0x08, {
	  start(isRead) { 
		if (window.app.sim.frontPanel.displayActive == false) return;
	    if (isRead) {
		    /*console.log("i2c start read");*/
			currentReadIndex=0;
			// forget the last write, otherwise stop() after this read (the
			// button poll) logs the previous write packet again
			currentWriteIndex = 0;

		} 
		else {
			currentWriteIndex = 0;
			current_i2c_write = [];
		}
		return true;
	  },      // ACK/NACK
	  // both panels on the bus (simulated + real through the I2C bridge):
	  // their button bits are ORed, like two sets of buttons on one panel
	  mergeExternalRead(extByte, localByte) {
		return (extByte | (localByte ?? 0)) & 0xFF;
	  },
	  holdSCL(type) { // clock stretching: true = the byte is not finished yet (only on reads, like the real PIC)
		return type === "rx" && window.app.sim.frontPanel.holdSCL === true;
	  },
	  write(databyte)   { // master -> slave
	  if (window.app.sim.frontPanel.displayActive == false) return;
      //
	    if (currentWriteIndex == 0) { lcd_row = databyte; }
		  else if (currentWriteIndex == 1) { lcd_col = databyte; }
      else if (currentWriteIndex == 2) { lcd_char_data = databyte;  }
      else if (currentWriteIndex == 3) {
        fp_i2c_byte_4 = databyte;
      }
      else if (currentWriteIndex == 4) {
        fp_i2c_byte_5 = databyte;
        updateLeds();
        if (fp_i2c_byte_4 & BYTE4_BITS.lcd_char_table_alt) {
            window.app.sim.frontPanel.lcd.setCGRAM(front_panel_cgram_bars);
        } else {
            window.app.sim.frontPanel.lcd.setCGRAM(front_panel_cgram_normal);
        }
        window.app.sim.frontPanel.lcd.renderChar(lcd_char_data, lcd_row-1, lcd_col-1);
      }
		  current_i2c_write[currentWriteIndex] = databyte;
      currentWriteIndex++;
      return true;
	  }, 
	  read() { // master reads slave 
	  if (window.app.sim.frontPanel.displayActive == false) return;
      let retVal = 0x00;
      if (currentReadIndex==0) {
        currentReadIndex = 1;
        
        retVal = front_panel_state_byte_A;
        if ((front_panel_state_byte_A & 0x01) === 0x01) { // wheel event
          front_panel_state_byte_A = 0x00;
        } else if ((front_panel_state_byte_A & 0x7C) !== (front_panel_state_byte_B & 0x7C)) {
          front_panel_state_byte_A = 0x00;
        } 
      } else if (currentReadIndex==1) {
        currentReadIndex = -1;
        retVal = front_panel_state_byte_B;
        if ((front_panel_state_byte_B & 0x83) !== 0) {
          front_panel_state_byte_B = 0x00;
        }
      }
      
      return retVal;

    },
	  stop()        { 
	  if (window.app.sim.frontPanel.displayActive == false) return;
      logI2C_write();
      return true;
	  }
	});
}

function appendRealFrontPanelButton(container, label, index) {
    let btn_el = appendButton(container, label);
    btn_el.onpointerdown = (e) => {
        btn_el.setPointerCapture(e.pointerId);
        buttonPressed(index);
    };
    btn_el.onpointerup = (e) => {
        buttonReleased(index);
    };
    btn_el.onpointercancel = (e) => {
        buttonReleased(index);
    };
}

function appendOneLedControl(container, id, label) {
    let led_el = appendDiv(container, "rego-led", `led-${id}`);
    let led_icon_el = document.createElement("span");
    led_icon_el.className = "led";
    let led_label_el = document.createElement("span");
    led_label_el.className = "label";
    led_label_el.textContent = label;
    led_el.appendChild(led_icon_el);
    led_el.appendChild(led_label_el);
    return led_el;
}

let fp_i2c_byte_4 = 0;
let fp_i2c_byte_5 = 0;
function setLed(name, enabled, blink) {
    const element = document.getElementById(`led-${name}`);

    element.classList.toggle("on", enabled);
    element.classList.toggle("blink", enabled && blink);
}

const BYTE4_BITS = {
    led_pump:           0x02,
    led_power:          0x04,
    led_warmwater:      0x08,
    led_alarm:          0x10,
    led_addheat:        0x20,   
    lcd_backlight:      0x40,
    lcd_char_table_alt: 0x80,
}

// The panel PIC (display fw v0.50) blinks bits 0..6 alike: it shifts out
// (byte4 & ~byte5) | (byte4 & byte5 & phase) to the LED shift register, with
// a free-running phase from its TMR0 ISR: 1 s on, 1 s off (4 MHz crystal).
// So every LED and the backlight can blink; bit 7 (charset) is not an output.
const BYTE5_BITS = {
    led_blink_pump:         0x02,
    led_blink_power:        0x04,
    led_blink_warmwater:    0x08,
    led_blink_alarm:        0x10,
    led_blink_addheat:      0x20,
    lcd_blink_backlight:    0x40,
}

function updateLeds() {

    setLed("power",
        (fp_i2c_byte_4 & BYTE4_BITS.led_power) !== 0,
        (fp_i2c_byte_5 & BYTE5_BITS.led_blink_power) !== 0
    );

    setLed("pump",
        (fp_i2c_byte_4 & BYTE4_BITS.led_pump) !== 0,
        (fp_i2c_byte_5 & BYTE5_BITS.led_blink_pump) !== 0,
    );

    setLed("addheat",
        (fp_i2c_byte_4 & BYTE4_BITS.led_addheat) !== 0,
        (fp_i2c_byte_5 & BYTE5_BITS.led_blink_addheat) !== 0,
    );

    setLed("warmwater",
        (fp_i2c_byte_4 & BYTE4_BITS.led_warmwater) !== 0,
        (fp_i2c_byte_5 & BYTE5_BITS.led_blink_warmwater) !== 0
    );

    setLed("alarm",
        (fp_i2c_byte_4 & BYTE4_BITS.led_alarm) !== 0,
        (fp_i2c_byte_5 & BYTE5_BITS.led_blink_alarm) !== 0
    );

    window.app.sim.frontPanel.lcd.setBacklight((fp_i2c_byte_4 & BYTE4_BITS.lcd_backlight) === 0);
}

let current_i2c_write = [];
let currentWriteIndex = 0;

let lcd_data_bytes = [];
let lcd_char_data = 0x20;
let lcd_row = 0;
let lcd_col = 0;

let currentReadIndex = 0;
let front_panel_state_byte_A = 0x00;
let front_panel_state_byte_B = 0x00;

function buttonPressed(bit) {
    front_panel_state_byte_A |= (1 << bit);
    front_panel_state_byte_B |= (1 << bit);
    //console.log("buttonPressed: " + bit + ", new state byte A:" + hex(front_panel_state_byte_A) + ", new state byte B:" + hex(front_panel_state_byte_B));
}

function buttonReleased(bit) {
    //front_panel_state_byte_A &= ~(1 << bit); // resets when reading i2c
    front_panel_state_byte_B &= ~(1 << bit);
    //console.log("buttonReleased: " + bit + ", new state byte A:" + hex(front_panel_state_byte_A) + ", new state byte B:" + hex(front_panel_state_byte_B));
}

function front_panel_wheel_left() {
  front_panel_state_byte_B = 0x81;
  front_panel_state_byte_A = 0x01;
}

function front_panel_wheel_right() {
  front_panel_state_byte_B = 0x01;
  front_panel_state_byte_A = 0x01;
}

function logI2C_write() {
  let databytes = "";
		for (let i=0;i<currentWriteIndex;i++) {
			if (i>0) { databytes += " "; }
			databytes += hex(current_i2c_write[i]);
		}
    if (databytes.length > 0 && window.app.sim.frontPanel.debugPrintI2C_write) {
		   console.log("i2c stop: " + databytes); 
           if (current_i2c_write[0] == 0x04 && current_i2c_write[1] == 0x14 && current_i2c_write[2] == 0x20) {
                console.log(cpu.getCallStackString());
           }
    }
}


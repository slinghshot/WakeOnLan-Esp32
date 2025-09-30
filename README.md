# ESP32 Wake-on-LAN Webserver Setup

## Hardware
- [ESP-WROOM-32 Development Board](https://www.amazon.com/ESP-WROOM-32-Development-Dual-Mode-Microcontroller-Integrated/dp/B0718T232Z?th=1)

## Step 1: Install USB Drivers (Windows)
1. Download the **Silicon Labs CP210x USB to UART Bridge VCP drivers** from:  
   👉 [https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers](https://www.silabs.com/developers/usb-to-uart-bridge-vcp-drivers)
2. Install the driver package.
3. Plug in the ESP32. In *Device Manager*, it should now appear as:  

## Step 2: Install Arduino IDE
1. Download and install the **Arduino IDE**:  
👉 [https://www.arduino.cc/en/software](https://www.arduino.cc/en/software)
2. Open Arduino IDE.


## Step 3: Select the Board
1. Select the board in the dropdown at the top.
2. From other boards select "ESP32 Dev Module" 

## Step 4: Upload the Sketch
1. Open the `.ino` file you want to upload (contains your Wi-Fi credentials and webserver code).
2. Click **Upload** (right arrow button).
3. When compilation finishes and it says *"Connecting..."*, **hold the “BOOT” button (labeled `IO0` or `100`) for a few seconds** until the upload starts.
4. Release the button once it begins uploading.

## Step 5: Verify
- After upload, the onboard LED will start **blinking while connecting to Wi-Fi**.  
- Once connected, the LED will stay **solid ON**.  

## Step 6: Access the Webserver
1. Check your router/network, get the IP Address of the ESP32
2. Visit http://{IP} 
   

/*
    Video: https://www.youtube.com/watch?v=oCMOYS71NIU
    Based on Neil Kolban example for IDF: https://github.com/nkolban/esp32-snippets/blob/master/cpp_utils/tests/BLE%20Tests/SampleNotify.cpp
    Ported to Arduino ESP32 by Evandro Copercini

   Create a BLE server that, once we receive a connection, will send periodic notifications.
   创建一个BLE服务器，一旦我们收到连接，将会周期性发送通知

   T使用步骤：
   1. 创建一个 BLE Server
   2. 创建一个 BLE Service
   3. 创建一个 BLE Characteristic
   4. 创建一个 BLE Descriptor
   5. 开始服务
   6. 开始广播


*/

// #include <BLEDevice.h>
// #include <BLEServer.h>
// #include <BLEUtils.h>
// #include <BLE2902.h>

// // BLE 服务器名称 服务器客户端的名称必须匹配
// #define bleServerName "ESP32-S-test"

// // 计时器变量
// unsigned long lastTime = 0;
// unsigned long timerDelay = 100;

// bool deviceConnected = false; // 设备已连接布尔变量

// float Volt = 220.00;    //电压值设置为220V
// float Current = 20.00;  //电流值设置为20A
// float Power = 440.00;  //功率设置位440W

// static char V_Value[8];  //定义局部静态变量 char型存放电压值字符串
// static char I_Value[8];  //定义局部静态变量 char型存放电流值字符串
// static char W_Value[8];  //定义局部静态变量 char型存放功率值字符串

// #define SERVICE_UUID "91bad492-b950-4226-aa2b-4ede9fa42f59" // 服务 UUID

// //  Characteristic特征  Descriptor描述 
// BLECharacteristic VCharacteristic(
//                     "cba1d466-344c-4be3-ab3f-189f80dd7518", 
//                     BLECharacteristic::PROPERTY_READ   |
//                     BLECharacteristic::PROPERTY_WRITE  |
//                     BLECharacteristic::PROPERTY_NOTIFY |
//                     BLECharacteristic::PROPERTY_INDICATE
//                   );
// BLEDescriptor VDescriptor(BLEUUID((uint16_t)0x2902));


// // Characteristic特征  Descriptor描述 
// BLECharacteristic ICharacteristic(
//                       "ca73b3ba-39f6-4ab3-91ae-186dc9577d99", 
//                       BLECharacteristic::PROPERTY_READ   |
//                       BLECharacteristic::PROPERTY_WRITE  |
//                       BLECharacteristic::PROPERTY_NOTIFY |
//                       BLECharacteristic::PROPERTY_INDICATE
//                     );

// BLEDescriptor IDescriptor(BLEUUID((uint16_t)0x2902));


// // Characteristic特征  Descriptor描述 
// BLECharacteristic PCharacteristic(
//                       "92ddd765-3e7d-11ed-b878-0242ac120002", 
//                       BLECharacteristic::PROPERTY_READ   |
//                       BLECharacteristic::PROPERTY_WRITE  |
//                       BLECharacteristic::PROPERTY_NOTIFY |
//                       BLECharacteristic::PROPERTY_INDICATE
//                     );

// BLEDescriptor PDescriptor(BLEUUID((uint16_t)0x2902));


// //回调函数 
// class MyServerCallbacks: public BLEServerCallbacks {
//   void onConnect(BLEServer* pServer) {
//     deviceConnected = true;// 客户端连接到服务器，状态为true
//   };
//   void onDisconnect(BLEServer* pServer) {
//     deviceConnected = false;
//   }
// };


// void setup() {
//   USBSerial.begin(115200);

//   //使用BLE服务器名称创建一个新的BLE设备
//   BLEDevice::init(bleServerName);

//   // 将 BLE 设备设置为服务器并分配回调函数   
//   BLEServer *pServer = BLEDevice::createServer();
//   pServer->setCallbacks(new MyServerCallbacks());

//   // Create the BLE Service                                          bmeService
//   BLEService *bmeService = pServer->createService(SERVICE_UUID); // 使用之前定义的服务 UUID 启动 BLE 服务

//   // VCharacteristic
//   bmeService->addCharacteristic(&VCharacteristic);
//   VDescriptor.setValue("V");
//   VCharacteristic.addDescriptor(&VDescriptor);
 

//   // ICharacteristic
//   bmeService->addCharacteristic(&ICharacteristic);
//   IDescriptor.setValue("I");
//   //ICharacteristic.addDescriptor(new BLE2902());
//   ICharacteristic.addDescriptor(&IDescriptor);


//   // PCharacteristic
//   bmeService->addCharacteristic(&PCharacteristic);
//   PCharacteristic.setValue("P");
//   //PCharacteristic.addDescriptor(new BLE2902());
//   PCharacteristic.addDescriptor(&PDescriptor);

//   // 启动服务，服务器启动广告
//   bmeService->start(); 
  
//   // Start advertising
//   BLEAdvertising *pAdvertising = BLEDevice::getAdvertising();
//   pAdvertising->addServiceUUID(SERVICE_UUID);
//   pServer->getAdvertising()->start();
//   USBSerial.println("Waiting a client connection to notify...");
// }


// void loop() {

// // 蓝牙通信
// if (deviceConnected) {
//     USBSerial.println("client connected.");
//     if ((millis() - lastTime) > timerDelay) {

//         dtostrf(Volt,6,2,V_Value); // dtostrf()函数：将float数据转换成char型字符串 6是输出字符串的总位数；2是输出字符串小数点后的位数
//         VCharacteristic.setValue(V_Value);
//         VCharacteristic.notify();
    
//         dtostrf(Current,6,2,I_Value); // dtostrf()函数：将float数据转换成char型字符串 6是输出字符串的总位数；2是输出字符串小数点后的位数
//         ICharacteristic.setValue(I_Value);  //设置电流的特征值
//         ICharacteristic.notify();   

//         dtostrf(Power,6,2,W_Value); // dtostrf()函数：将float数据转换成char型字符串 6是输出字符串的总位数；2是输出字符串小数点后的位数
//         PCharacteristic.setValue(W_Value);  //设置电流的特征值
//         PCharacteristic.notify();           
        
//         USBSerial.print(" - V_Value: ");
//         USBSerial.println(V_Value); 
//         USBSerial.print(" - I_Value: ");
//         USBSerial.println(I_Value);
//         USBSerial.print(" - W_Value: ");
//         USBSerial.println(W_Value);

//         lastTime = millis();
//     }
//   }
//   else{USBSerial.println("client connection failed.");}
  
//   delay(50);
// }

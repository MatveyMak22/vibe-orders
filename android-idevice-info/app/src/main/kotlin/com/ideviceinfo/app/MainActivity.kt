package com.ideviceinfo.app

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.hardware.usb.UsbConstants
import android.hardware.usb.UsbDevice
import android.hardware.usb.UsbDeviceConnection
import android.hardware.usb.UsbEndpoint
import android.hardware.usb.UsbInterface
import android.hardware.usb.UsbManager
import android.os.Build
import android.os.Bundle
import android.widget.Button
import android.widget.TextView
import androidx.appcompat.app.AppCompatActivity
import org.json.JSONObject

class MainActivity : AppCompatActivity() {

    companion object {
        private const val ACTION_USB_PERMISSION = "com.ideviceinfo.USB_PERMISSION"
        private const val APPLE_VENDOR_ID = 0x05AC

        // Apple usbmux interface identifiers
        private const val USB_CLASS_VENDOR_SPEC = 0xFF
        private const val USB_SUBCLASS_APPLE_MUX = 0xFE
        private const val USB_PROTOCOL_APPLE_MUX = 0x02
    }

    private lateinit var usbManager: UsbManager
    private lateinit var tvStatus: TextView
    private lateinit var tvResult: TextView
    private lateinit var btnCheck: Button

    private var pendingDevice: UsbDevice? = null

    private val usbPermissionReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action == ACTION_USB_PERMISSION) {
                val granted = intent.getBooleanExtra(UsbManager.EXTRA_PERMISSION_GRANTED, false)
                val device = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                    intent.getParcelableExtra(UsbManager.EXTRA_DEVICE, UsbDevice::class.java)
                } else {
                    @Suppress("DEPRECATION")
                    intent.getParcelableExtra(UsbManager.EXTRA_DEVICE)
                }
                if (granted && device != null) {
                    connectAndReadInfo(device)
                } else {
                    setStatus("USB permission denied")
                }
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)

        usbManager = getSystemService(USB_SERVICE) as UsbManager
        tvStatus = findViewById(R.id.tvStatus)
        tvResult = findViewById(R.id.tvResult)
        btnCheck = findViewById(R.id.btnCheckDevice)

        btnCheck.setOnClickListener { checkDevice() }

        val filter = IntentFilter(ACTION_USB_PERMISSION)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            registerReceiver(usbPermissionReceiver, filter, RECEIVER_NOT_EXPORTED)
        } else {
            registerReceiver(usbPermissionReceiver, filter)
        }

        // Handle auto-launch via USB_DEVICE_ATTACHED
        if (intent?.action == UsbManager.ACTION_USB_DEVICE_ATTACHED) {
            checkDevice()
        }
    }

    override fun onDestroy() {
        super.onDestroy()
        unregisterReceiver(usbPermissionReceiver)
    }

    private fun checkDevice() {
        setStatus(getString(R.string.status_searching))
        tvResult.text = ""

        val device = findIPhone()
        if (device == null) {
            setStatus("No iPhone found. Check USB OTG connection.")
            return
        }

        setStatus("Found: ${device.productName ?: "Apple device"} (${device.deviceName})")

        if (usbManager.hasPermission(device)) {
            connectAndReadInfo(device)
        } else {
            setStatus(getString(R.string.status_permission))
            pendingDevice = device
            val flags = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                PendingIntent.FLAG_MUTABLE
            } else {
                0
            }
            val pi = PendingIntent.getBroadcast(this, 0, Intent(ACTION_USB_PERMISSION), flags)
            usbManager.requestPermission(device, pi)
        }
    }

    private fun findIPhone(): UsbDevice? {
        return usbManager.deviceList.values.firstOrNull { it.vendorId == APPLE_VENDOR_ID }
    }

    /**
     * Find the Apple usbmux interface and its bulk endpoints.
     * Interface class=0xFF, subclass=0xFE, protocol=0x02
     */
    private fun findMuxInterface(device: UsbDevice): MuxInterfaceInfo? {
        for (i in 0 until device.interfaceCount) {
            val iface = device.getInterface(i)
            if (iface.interfaceClass == USB_CLASS_VENDOR_SPEC &&
                iface.interfaceSubclass == USB_SUBCLASS_APPLE_MUX &&
                iface.interfaceProtocol == USB_PROTOCOL_APPLE_MUX
            ) {
                var bulkIn: UsbEndpoint? = null
                var bulkOut: UsbEndpoint? = null
                for (j in 0 until iface.endpointCount) {
                    val ep = iface.getEndpoint(j)
                    if (ep.type == UsbConstants.USB_ENDPOINT_XFER_BULK) {
                        if (ep.direction == UsbConstants.USB_DIR_IN) {
                            bulkIn = ep
                        } else {
                            bulkOut = ep
                        }
                    }
                }
                if (bulkIn != null && bulkOut != null) {
                    return MuxInterfaceInfo(iface, bulkIn, bulkOut)
                }
            }
        }
        return null
    }

    private fun connectAndReadInfo(device: UsbDevice) {
        setStatus(getString(R.string.status_connecting))

        val muxInfo = findMuxInterface(device)
        if (muxInfo == null) {
            setStatus("Error: Cannot find Apple usbmux interface")
            tvResult.text = buildInterfaceDebugInfo(device)
            return
        }

        val connection: UsbDeviceConnection? = usbManager.openDevice(device)
        if (connection == null) {
            setStatus("Error: Cannot open USB device")
            return
        }

        if (!connection.claimInterface(muxInfo.iface, true)) {
            setStatus("Error: Cannot claim USB interface")
            connection.close()
            return
        }

        val fd = connection.fileDescriptor
        val bulkInAddr = muxInfo.bulkIn.address
        val bulkOutAddr = muxInfo.bulkOut.address

        setStatus(getString(R.string.status_reading) +
                "\nFD=$fd, IN=0x${bulkInAddr.toString(16)}, OUT=0x${bulkOutAddr.toString(16)}")

        // Run native call on background thread
        Thread {
            val jsonStr = NativeBridge.getDeviceInfoJSON(fd, bulkInAddr, bulkOutAddr)
            runOnUiThread {
                displayResult(jsonStr)
                connection.releaseInterface(muxInfo.iface)
                connection.close()
            }
        }.start()
    }

    private fun displayResult(jsonStr: String) {
        try {
            val json = JSONObject(jsonStr)
            if (json.has("error")) {
                setStatus("Error: ${json.getString("error")}")
                tvResult.text = jsonStr
                return
            }

            setStatus(getString(R.string.status_done))
            val sb = StringBuilder()
            sb.appendLine("═══ iPhone Device Info ═══")
            sb.appendLine()

            val fields = listOf(
                "ProductType" to "Model",
                "ProductVersion" to "iOS Version",
                "SerialNumber" to "Serial",
                "UniqueDeviceID" to "UDID",
                "ActivationState" to "Activation",
                "BatteryCycleCount" to "Battery Cycles"
            )

            for ((key, label) in fields) {
                if (json.has(key)) {
                    sb.appendLine("$label:")
                    sb.appendLine("  ${json.getString(key)}")
                    sb.appendLine()
                }
            }

            sb.appendLine("═══ Raw JSON ═══")
            sb.appendLine(json.toString(2))

            tvResult.text = sb.toString()
        } catch (e: Exception) {
            setStatus("Parse error: ${e.message}")
            tvResult.text = jsonStr
        }
    }

    private fun setStatus(text: String) {
        tvStatus.text = text
    }

    private fun buildInterfaceDebugInfo(device: UsbDevice): String {
        val sb = StringBuilder()
        sb.appendLine("Device interfaces (debug):")
        for (i in 0 until device.interfaceCount) {
            val iface = device.getInterface(i)
            sb.appendLine("  Interface $i: class=0x${iface.interfaceClass.toString(16)}" +
                    " sub=0x${iface.interfaceSubclass.toString(16)}" +
                    " proto=0x${iface.interfaceProtocol.toString(16)}")
            for (j in 0 until iface.endpointCount) {
                val ep = iface.getEndpoint(j)
                sb.appendLine("    EP $j: addr=0x${ep.address.toString(16)}" +
                        " type=${ep.type} dir=${ep.direction}")
            }
        }
        return sb.toString()
    }

    private data class MuxInterfaceInfo(
        val iface: UsbInterface,
        val bulkIn: UsbEndpoint,
        val bulkOut: UsbEndpoint
    )
}

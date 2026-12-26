// SPDX-FileCopyrightText: 2026 Baris Altuncay
// SPDX-License-Identifier: GPL-3.0-or-later
package io.github.issue.qsatip

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue

/** What to search for channels with, on the phone and the TV. */
class ScanForm {
    companion object {
        val modulations = listOf("256qam", "128qam", "64qam")

        fun systemName(system: String) = when (system) {
            "dvbt" -> "Terrestrial (DVB-T/T2)"
            "dvbc" -> "Cable (DVB-C)"
            "dvbs" -> "Satellite (DVB-S/S2)"
            else -> system
        }

        private fun number(text: String) = text.trim().replace(',', '.').toDoubleOrNull()
    }

    var systems by mutableStateOf(listOf<String>())
        private set
    var system by mutableStateOf("")
        private set
    var countries by mutableStateOf(listOf<ScanChoice>())
        private set
    /** "" for a band scan or an own frequency. */
    var country by mutableStateOf("")
        private set
    /** Regions, or providers for cable. */
    var regions by mutableStateOf(listOf<ScanChoice>())
        private set
    var region by mutableStateOf("")
    var vhf by mutableStateOf(false)
    var frequency by mutableStateOf("")
    var symbolRate by mutableStateOf("")
    var modulation by mutableIntStateOf(0)
    var antenna by mutableStateOf(listOf<AntennaInput>())
        private set
    /** From 0; the server counts from 1. */
    var input by mutableIntStateOf(0)
    var ownTransponder by mutableStateOf(false)
    var vertical by mutableStateOf(false)

    val positions by lazy { Core.satellitePositions() }

    init {
        readAntenna()
        input = antenna.indexOfFirst { it.used }.coerceAtLeast(0)
    }

    /** What the server's tuners can receive. */
    fun offer(systems: List<String>) {
        this.systems = systems
        if (system !in systems)
            chooseSystem(systems.firstOrNull() ?: "")
    }

    fun chooseSystem(system: String) {
        this.system = system
        frequency = ""
        symbolRate = if (system == "dvbs") "22000" else "6900"
        val listed = system == "dvbt" || system == "dvbc"
        countries = if (listed) Core.scanCountries(system) else emptyList()
        val preferred = if (listed) Core.scanDefaultCountry(system) else ""
        chooseCountry(if (countries.any { it.value == preferred }) preferred else "")
    }

    fun chooseCountry(country: String) {
        this.country = country
        regions = if (country.isEmpty()) emptyList() else Core.scanRegions(system, country)
        region = regions.firstOrNull()?.value ?: ""
    }

    fun readAntenna() {
        antenna = Core.antenna()
        input = input.coerceIn(0, maxOf(0, antenna.lastIndex))
    }

    /** [position] is one of [positions], null for an input that isn't used. */
    fun setSatellite(input: Int, position: SatellitePosition?) {
        Core.setAntenna(input + 1, AntennaInput(position != null, position?.orbital ?: 0))
        readAntenna()
    }

    fun setInputs(count: Int) {
        Core.setInputCount(count)
        readAntenna()
    }

    fun satellite(input: Int) = antenna.getOrNull(input)?.takeIf { it.used }?.let { Core.positionName(it.orbital) }

    /** Null while something is missing. */
    val options: ScanOptions?
        get() {
            val rate = symbolRate.trim().toIntOrNull()
            val mhz = number(frequency)
            return when (system) {
                "dvbt" -> ScanOptions(system, region = region, vhf = vhf).takeIf { country.isEmpty() || region.isNotEmpty() }
                "dvbc" -> when {
                    country.isNotEmpty() -> ScanOptions(system, region = region).takeIf { region.isNotEmpty() }
                    rate == null || frequency.isNotBlank() && mhz == null -> null
                    else -> ScanOptions(system, frequency = mhz ?: 0.0, symbolRate = rate, modulation = modulations[modulation])
                }
                "dvbs" -> when {
                    !ownTransponder -> ScanOptions(system, src = input + 1).takeIf { antenna.getOrNull(input)?.used == true }
                    rate == null || mhz == null || mhz <= 0 -> null
                    else -> ScanOptions(system, src = input + 1, frequency = mhz, symbolRate = rate,
                        polarization = if (vertical) "v" else "h")
                }
                else -> null
            }
        }

    /** What the search starts from. */
    val explanation
        get() = when {
            system == "dvbs" && ownTransponder ->
                "One known transponder is enough: the search follows the network from there."
            system == "dvbs" -> "Starts from the known transponders of the satellite and follows the network."
            system == "dvbc" && country.isNotEmpty() -> "Starts from the known frequencies of the provider."
            system == "dvbc" -> "With a frequency, the search follows the network from there. Without one it tries " +
                "every channel, which takes long."
            system == "dvbt" && country.isNotEmpty() -> "Starts from the known frequencies of the region. The data can " +
                "be old; if nothing turns up, search all channels instead."
            system == "dvbt" -> "Tries every channel of the UHF band, and of VHF if switched on."
            else -> "The server does not say which tuners it has."
        }
}

package org.nightlife.nightword

import org.junit.Assume.assumeTrue
import org.junit.BeforeClass

/**
 * Runs [CoreContractChecks] on the development machine against a macOS build of a core and of the JNI
 * glue. Skipped unless testsupport/host_tests.sh supplies the libraries. Not evidence about Android.
 */
class HostCoreTest : CoreContractChecks() {
    override val fakeCore = System.getProperty("nightlife.core") == "fake"

    companion object {
        @BeforeClass @JvmStatic fun librariesProvided() {
            assumeTrue("Run testsupport/host_tests.sh to build host libraries", System.getProperty("nightlife.core") != null)
        }
    }
}

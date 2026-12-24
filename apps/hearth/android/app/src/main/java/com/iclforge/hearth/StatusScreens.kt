package com.iclforge.hearth

/**
 * Which of the sink screens is up when there are no lyrics to show, and what it says:
 * S0 starting, S1 idle, S10 attention. A function of what the app
 * knows, so that the rules are held by tests without a screen.
 */
object StatusScreens {
    enum class Kind {
        /** S0: the sink is not up yet, or the box has no address on a network. */
        STARTING,

        /** S1: connected or not, nothing playing. */
        IDLE,

        /** S10: the sink did not start, the stream was refused, the link dropped. */
        ATTENTION,
    }

    /** Why the attention screen is up. */
    enum class Attention { NOT_STARTED, REFUSED, LOST }

    data class Inputs(
        /** The native sink is up. */
        val running: Boolean,
        /** Why it did not start, when it did not. */
        val startError: String?,
        /** The box's address on the network, none when it has none. */
        val address: String?,
        /** The pass-through link's news, if fresh. */
        val linkNews: LinkHealth.Kind?,
        /** The stream that is playing is decoded here, so the pass-through link's news is not about it. */
        val decoding: Boolean,
    )

    data class Choice(val kind: Kind, val attention: Attention? = null)

    /**
     * The sink that did not start, then a refusal or a lost link, then the network: the most that the
     * person can do something about first. No receiver is needed: a stream the HDMI route does not take
     * is decoded here and played by whatever the box is connected to.
     */
    fun choose(inputs: Inputs): Choice = when {
        inputs.startError != null -> Choice(Kind.ATTENTION, attention = Attention.NOT_STARTED)
        !inputs.decoding && inputs.linkNews == LinkHealth.Kind.REFUSED -> Choice(Kind.ATTENTION, attention = Attention.REFUSED)
        !inputs.decoding && inputs.linkNews == LinkHealth.Kind.LOST -> Choice(Kind.ATTENTION, attention = Attention.LOST)
        !inputs.running || inputs.address == null -> Choice(Kind.STARTING)
        else -> Choice(Kind.IDLE)
    }
}

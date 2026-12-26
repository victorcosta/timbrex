#pragma once

#include <juce_core/juce_core.h>

#include <csignal>
#include <functional>

/** Um servidor HTTP de uma resposta só: `answer` recebe a conexão depois de lido o pedido. */
struct OneShotServer final : juce::Thread
{
    explicit OneShotServer (std::function<void (juce::StreamingSocket&)> a) : juce::Thread ("servidor de teste"), answer (std::move (a))
    {
       #ifdef SIGPIPE
        std::signal (SIGPIPE, SIG_IGN);   // escrever depois de o cliente desistir é parte dos testes
       #endif
        ready = listener.createListener (0, "127.0.0.1");
        startThread();
    }
    ~OneShotServer() override { listener.close(); stopThread (5000); }

    void run() override
    {
        const std::unique_ptr<juce::StreamingSocket> client (listener.waitForNextConnection());
        if (client == nullptr)
            return;
        char data[2048];
        while (! request.contains ("\r\n\r\n") && client->waitUntilReady (true, 2000) == 1)
        {
            const int n = client->read (data, (int) sizeof (data), false);
            if (n <= 0) break;
            request << juce::String::fromUTF8 (data, n);
        }
        answer (*client);
    }
    juce::String address() const { return "http://127.0.0.1:" + juce::String (listener.getBoundPort()) + "/latest"; }

    static void send (juce::StreamingSocket& s, const juce::String& text) { s.write (text.toRawUTF8(), (int) text.getNumBytesAsUTF8()); }
    static juce::String http (const juce::String& status, const juce::String& body)
    {
        return "HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nContent-Length: " + juce::String (body.getNumBytesAsUTF8()) + "\r\nConnection: close\r\n\r\n" + body;
    }

    juce::StreamingSocket listener;
    std::function<void (juce::StreamingSocket&)> answer;
    juce::String request;
    bool ready = false;
};

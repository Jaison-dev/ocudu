// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#include "sctp_network_gateway_common_impl.h"
#include "ocudu/gateways/sctp_network_server.h"
#include "ocudu/support/async/manual_event.h"
#include <algorithm>
#include <list>
#include <openssl/bio.h>
#include <openssl/err.h>
#include <openssl/ssl.h>
#include <unordered_map>
#include <vector>

struct sctp_sndrcvinfo;
struct sctp_assoc_change;

namespace ocudu {

/// Implements an SCTP server, capable of handling multiple SCTP associations.
///
/// The io_broker thread only performs the raw sctp_recvmsg.
//  All data and notification handling is deferred back to app_exec.
class sctp_network_server_impl : public sctp_network_server, public sctp_network_gateway_common_impl
{
  explicit sctp_network_server_impl(const sctp_network_gateway_config& sctp_cfg,
                                    io_broker&                         broker,
                                    task_executor&                     io_rx_executor,
                                    task_executor&                     app_exec,
                                    sctp_network_association_factory&  assoc_factory);

public:
  ~sctp_network_server_impl() override;

  void stop() override;

  static std::unique_ptr<sctp_network_server> create(const sctp_network_gateway_config& sctp_cfg,
                                                     io_broker&                         broker,
                                                     task_executor&                     io_rx_executor,
                                                     task_executor&                     app_exec,
                                                     sctp_network_association_factory&  assoc_factory);

  int get_socket_fd() const override { return socket.fd().value(); }

  void receive();

  bool listen() override;

  std::optional<uint16_t> get_listen_port() override;

  async_task<bool> connect(std::vector<transport_layer_address> dest_addrs) override;

private:
  class sctp_send_notifier;

  struct sctp_associaton_context {
    const int                          assoc_id;
    transport_layer_address            addr;
    std::shared_ptr<std::atomic<bool>> association_shutdown_received;

    std::unique_ptr<sctp_association_sdu_notifier> sctp_data_recv_notifier;

    sctp_associaton_context(int assoc_id);

    // DTLS info
    std::optional<sctp_dtls_gateway_config::dtls_mode> dtls_mode;
    SSL*                                               ssl    = nullptr;
    BIO*                                               bio    = nullptr;
    sctp_network_server_impl*                          parent = nullptr;

    void receive()
    {
      if (not dtls_mode.has_value()) {
        report_error("no mode available");
      }
      fmt::println("associacion specific recv={}", assoc_id);
      if (not SSL_is_init_finished(ssl)) {
        /// Do the handshake.
        int ret = -1;
        if (dtls_mode == sctp_dtls_gateway_config::dtls_mode::server) {
          ret = SSL_accept(ssl);
        } else {
          ret = SSL_connect(ssl);
        }

        if (ret == 1) {
          std::string msg = dtls_mode == sctp_dtls_gateway_config::dtls_mode::server ? "accept" : "connect";
          fmt::println("{} sucessful. recv={} ret={}", msg, assoc_id, ret);
          parent->logger.error("{} sucessful. recv={} ret={}", msg, assoc_id, ret);
          parent->mark_connection_as_complete(addr);
          return;
        }

        /// Log errors.
        int err = SSL_get_error(ssl, ret);
        switch (err) {
          case SSL_ERROR_ZERO_RETURN:
            fprintf(stderr, "SSL_connect failed with SSL_ERROR_ZERO_RETURN\n");
            break;
          case SSL_ERROR_WANT_READ:
            fprintf(stderr, "SSL_connect failed with SSL_ERROR_WANT_READ\n");
            break;
          case SSL_ERROR_WANT_WRITE:
            fprintf(stderr, "SSL_connect failed with SSL_ERROR_WANT_WRITE\n");
            break;
          case SSL_ERROR_WANT_CONNECT:
            fprintf(stderr, "SSL_connect failed with SSL_ERROR_WANT_CONNECT\n");
            break;
          case SSL_ERROR_WANT_ACCEPT:
            fprintf(stderr, "SSL_connect failed with SSL_ERROR_WANT_ACCEPT\n");
            break;
          case SSL_ERROR_WANT_X509_LOOKUP:
            fprintf(stderr, "SSL_connect failed with SSL_ERROR_WANT_X509_LOOKUP\n");
            break;
          case SSL_ERROR_SYSCALL:
            fprintf(stderr, "SSL_connect failed with SSL_ERROR_SYSCALL\n");
            break;
          case SSL_ERROR_SSL: {
            fprintf(stderr, "SSL_connect failed with SSL_ERROR_SSL\n");
            unsigned long e = ERR_get_error();
            char          buf[256];
            ERR_error_string_n(e, buf, sizeof(buf));
            printf("OpenSSL handshake error: %s\n", buf);
          } break;
          default:
            fprintf(stderr, "SSL_connect failed with unknown error\n");
            break;
        }
        if (err != SSL_ERROR_WANT_READ && err != SSL_ERROR_WANT_WRITE) {
          report_error("connect/accept failed. err={}", err);
        }
        return;
      }
      /// SSL should be initialized from here on.
      std::array<uint8_t, 9000> buff;
      int                       len = SSL_read(ssl, buff.data(), 9000);
      fmt::println("Read {} bytes from SSL", len);

      // Note: For SCTP, we avoid byte buffer allocation failures by resorting to fallback allocation.
      sctp_data_recv_notifier->on_new_sdu(byte_buffer{byte_buffer::fallback_allocation_tag{}, buff});
    }

    static void dtls_notification_cb(BIO* bio, void* context, void* buf)
    {
      auto* self = static_cast<sctp_associaton_context*>(context);

      self->handle_notification(buf);
    }

    void handle_notification(void* buf)
    {
      auto* notif = static_cast<union sctp_notification*>(buf);
      /// Handling notifications.
      switch (notif->sn_header.sn_type) {
        case SCTP_ASSOC_CHANGE: {
          const struct sctp_assoc_change* n = &notif->sn_assoc_change;
          switch (n->sac_state) {
            case SCTP_COMM_UP:
              /// handle_sctp_comm_up(*n, src_addr, src_addr_len);
              fmt::println("Conn up");
              break;
            case SCTP_COMM_LOST:
              fmt::println("Conn lost");
              /// handle_sctp_comm_lost(n->sac_assoc_id);
              break;
            case SCTP_CANT_STR_ASSOC:
              /// handle_cannot_start_association(n->sac_assoc_id, src_addr, src_addr_len);
              fmt::println("Conn lost");
              break;
            case SCTP_SHUTDOWN_COMP:
              /// handle_sctp_shutdown_comp(n->sac_assoc_id);
              fmt::println("Shutdown complete");
              break;
            default:
              break;
          }
          break;
        }
      }
    }
  };

  // We use unique_ptr to maintain address stability.
  using association_map      = std::unordered_map<int, sctp_associaton_context>;
  using association_iterator = association_map::iterator;

  // Create a bind SCTP socket.
  bool create_and_bind();

  // Subscribe to IO broker to listen for incoming SCTP messages/events.
  bool subscribe_to_broker();

  void handle_socket_shutdown(const char* cause);

  void handle_data(int assoc_id, span<const uint8_t> payload);
  void handle_notification(span<const uint8_t>           payload,
                           const struct sctp_sndrcvinfo& sri,
                           const sockaddr&               src_addr,
                           socklen_t                     src_addr_len);
  void handle_association_shutdown(int assoc_id, const char* cause);
  void handle_sctp_shutdown_comp(int assoc_id);
  void handle_sctp_comm_lost(int assoc_id);
  void
  handle_sctp_comm_up(const struct sctp_assoc_change& assoc_change, const sockaddr& src_addr, socklen_t src_addr_len);
  void handle_cannot_start_association(int assoc_id, const sockaddr& src_addr, socklen_t src_addr_len);

  /// Remove association from the map, triggering recv notifier destruction.sctp_network_
  void remove_association(int assoc_id);

  struct pending_connect {
    std::vector<transport_layer_address> dest_addrs;
    manual_event<bool>                   event;

    bool contains(const transport_layer_address& addr) const
    {
      return std::find(dest_addrs.begin(), dest_addrs.end(), addr) != dest_addrs.end();
    }
  };

  void mark_connection_as_complete(const transport_layer_address& addr);

  io_broker&                        broker;
  task_executor&                    io_rx_executor;
  task_executor&                    app_exec;
  sctp_network_association_factory& assoc_factory;

  /// Keep-alive token used to cancel deferred tasks on shutdown. Only accessed from app_exec.
  std::shared_ptr<bool> keepalive_token;

  association_map            associations;
  std::list<pending_connect> pending_connects;

  // DTLS related variables.
  bool     enable_dtls = true;
  SSL_CTX* ssl_ctx;
};

} // namespace ocudu

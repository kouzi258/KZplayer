import type { FastifyPluginAsync } from 'fastify';
import { AuthService } from '../auth/authService.js';
import { FavoriteService } from '../favorites/favoriteService.js';
import { MediaService } from '../media/mediaService.js';
import { PlaylistService } from '../playlists/playlistService.js';
import { wsResult } from '../../core/envelope.js';

type WsRequest = {
  type?: string;
  request_id?: string;
  payload?: Record<string, unknown>;
};

export const wsRoutes: FastifyPluginAsync = async (app) => {
  const auth = new AuthService(app.qt.store);
  const favorites = new FavoriteService(app.qt.store);
  const media = new MediaService(app.qt.catalog, app.qt.config);
  const playlists = new PlaylistService(app.qt.store, app.qt.config, app.qt.catalog);

  app.get('/ws', { websocket: true }, (socket) => {
    socket.on('message', async (raw: { toString(): string }) => {
      let request: WsRequest;
      try {
        request = JSON.parse(raw.toString()) as WsRequest;
      } catch {
        socket.send(JSON.stringify({ type: 'error', request_id: '', code: 4000, message: 'invalid json', payload: {} }));
        return;
      }

      const type = request.type ?? '';
      const payload = request.payload ?? {};
      try {
        if (type === 'hello') {
          socket.send(JSON.stringify(wsResult(request, 'hello_ack', { server: 'qtmusic-fastify' })));
        } else if (type === 'health') {
          socket.send(JSON.stringify(wsResult(request, 'health_ack', { status: 'alive' })));
        } else if (type === 'user.register') {
          const result = await auth.register({
            username: String(payload.username ?? ''),
            password: String(payload.password ?? ''),
            nickname: String(payload.nickname ?? ''),
            email: String(payload.email ?? ''),
            phone: String(payload.phone ?? '')
          });
          if (!result.ok) {
            socket.send(JSON.stringify(wsResult(request, 'user.register.result', {}, 4001, result.message)));
          } else {
            socket.send(JSON.stringify(wsResult(request, 'user.register.result', {
              user_id: result.user.userId,
              username: result.user.username
            })));
          }
        } else if (type === 'user.login') {
          const result = await auth.login(String(payload.username ?? ''), String(payload.password ?? ''));
          if (!result.ok) {
            socket.send(JSON.stringify(wsResult(request, 'user.login.result', {}, 4010, result.message)));
          } else {
            socket.send(JSON.stringify(wsResult(request, 'user.login.result', {
              token: result.token,
              nickname: result.user.nickname,
              username: result.user.username,
              user_id: result.user.userId
            })));
          }
        } else if (type === 'user.musicdb.get') {
          const scope = String(payload.scope ?? 'favorite') || 'favorite';
          const rows = await favorites.list(
            String(payload.user_id ?? ''),
            scope,
            Number(payload.limit ?? 5000),
            Number(payload.offset ?? 0)
          );
          socket.send(JSON.stringify(wsResult(request, 'user.musicdb.get.result', {
            scope,
            list: rows.map((row) => ({
              music_id: row.musicId,
              title: row.title,
              artist: row.artist,
              album: row.album,
              duration: row.duration,
              stream_url: row.streamUrl,
              music_url: row.musicUrl,
              download_url: row.downloadUrl,
              cover_url: row.coverUrl,
              lyric_url: row.lyricUrl,
              quality: row.quality
            }))
          })));
        } else if (type === 'music.favorite.add') {
          await favorites.add(payload);
          socket.send(JSON.stringify(wsResult(request, 'music.favorite.add.result', {
            scope: String(payload.scope ?? 'favorite'),
            music_id: String(payload.music_id ?? '')
          })));
        } else if (type === 'music.favorite.remove') {
          const scope = String(payload.scope ?? 'favorite') || 'favorite';
          const musicId = String(payload.music_id ?? '');
          await favorites.remove(String(payload.user_id ?? ''), scope, musicId);
          socket.send(JSON.stringify(wsResult(request, 'music.favorite.remove.result', { scope, music_id: musicId })));
        } else if (type === 'playlist.list') {
          const rows = await playlists.list(String(payload.user_id ?? ''), Boolean(payload.include_public ?? true));
          const links = await app.qt.store.playlistSongs();
          socket.send(JSON.stringify(wsResult(request, 'playlist.list.result', {
            list: rows.map((row) => playlists.playlistPayload(
              row,
              links.filter((link) => link.playlistId === row.playlistId).length
            ))
          })));
        } else if (type === 'playlist.create') {
          const playlist = await playlists.create({
            userId: String(payload.user_id ?? ''),
            title: String(payload.title ?? ''),
            coverUrl: String(payload.cover_url ?? ''),
            description: String(payload.description ?? ''),
            isPublic: Boolean(payload.is_public ?? false)
          });
          socket.send(JSON.stringify(wsResult(request, 'playlist.create.result', {
            playlist: playlists.playlistPayload(playlist)
          })));
        } else if (type === 'playlist.update') {
          const playlist = await playlists.update({
            playlistId: String(payload.playlist_id ?? ''),
            userId: payload.user_id === undefined ? undefined : String(payload.user_id),
            title: payload.title === undefined ? undefined : String(payload.title),
            coverUrl: payload.cover_url === undefined ? undefined : String(payload.cover_url),
            description: payload.description === undefined ? undefined : String(payload.description),
            isPublic: payload.is_public === undefined ? undefined : Boolean(payload.is_public),
            sortOrder: payload.sort_order === undefined ? undefined : Number(payload.sort_order)
          });
          socket.send(JSON.stringify(wsResult(request, 'playlist.update.result', {
            playlist: playlists.playlistPayload(playlist)
          })));
        } else if (type === 'playlist.remove') {
          const playlistId = String(payload.playlist_id ?? '');
          await playlists.remove(playlistId);
          socket.send(JSON.stringify(wsResult(request, 'playlist.remove.result', { playlist_id: playlistId })));
        } else if (type === 'playlist.music.list') {
          const playlistId = String(payload.playlist_id ?? '');
          const rows = await playlists.songs(playlistId);
          socket.send(JSON.stringify(wsResult(request, 'playlist.music.list.result', {
            playlist_id: playlistId,
            list: rows.map((row) => media.payload(row))
          })));
        } else if (type === 'playlist.music.add') {
          const playlistId = String(payload.playlist_id ?? '');
          const musicId = String(payload.music_id ?? '');
          await playlists.addSong(playlistId, musicId, payload.position === undefined ? undefined : Number(payload.position));
          socket.send(JSON.stringify(wsResult(request, 'playlist.music.add.result', {
            playlist_id: playlistId,
            music_id: musicId
          })));
        } else if (type === 'playlist.music.remove') {
          const playlistId = String(payload.playlist_id ?? '');
          const musicId = String(payload.music_id ?? '');
          await playlists.removeSong(playlistId, musicId);
          socket.send(JSON.stringify(wsResult(request, 'playlist.music.remove.result', {
            playlist_id: playlistId,
            music_id: musicId
          })));
        } else {
          socket.send(JSON.stringify(wsResult(request, type ? `${type}.result` : 'error', {}, 4004, 'unknown message type')));
        }
      } catch (error) {
        const message = error instanceof Error ? error.message : 'server error';
        socket.send(JSON.stringify(wsResult(request, type ? `${type}.result` : 'error', {}, 5000, message)));
      }
    });
  });
};

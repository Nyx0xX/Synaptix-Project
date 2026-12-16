import React, { Suspense } from 'react';
import { PortalLoadingFallback } from '../../shared-interface/PortalLoadingFallback.js';
import { HomePage } from './HomePage.js';
import { AboutAndGuidesPage } from './AboutAndGuidesPage.js';
import { WorldAtlasPage } from './WorldAtlasPage.js';
import { ServerStatusPage } from './ServerStatusPage.js';
import { LeaderboardsPage } from './LeaderboardsPage.js';
import { WebStorePage } from './WebStorePage.js';
import { DownloadPage } from './DownloadPage.js';

const LazyNewsPage = React.lazy(() =>
  import('./NewsPage.js').then((module) => ({ default: module.NewsPage }))
);
const LazyNewsArticlePage = React.lazy(() =>
  import('./NewsArticlePage.js').then((module) => ({ default: module.NewsArticlePage }))
);
const LazyArmoryProfilePage = React.lazy(() =>
  import('./ArmoryProfilePage.js').then((module) => ({ default: module.ArmoryProfilePage }))
);
const LazyMediaGalleryPage = React.lazy(() =>
  import('./MediaGalleryPage.js').then((module) => ({ default: module.MediaGalleryPage }))
);

function NewsPage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyNewsPage />
    </Suspense>
  );
}

function NewsArticlePage(props: React.ComponentProps<typeof LazyNewsArticlePage>): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyNewsArticlePage {...props} />
    </Suspense>
  );
}

function ArmoryProfilePage(
  props: React.ComponentProps<typeof LazyArmoryProfilePage>
): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyArmoryProfilePage {...props} />
    </Suspense>
  );
}

function MediaGalleryPage(): React.ReactElement {
  return (
    <Suspense fallback={<PortalLoadingFallback />}>
      <LazyMediaGalleryPage />
    </Suspense>
  );
}

export {
  HomePage,
  NewsPage,
  NewsArticlePage,
  AboutAndGuidesPage,
  WorldAtlasPage,
  ArmoryProfilePage,
  MediaGalleryPage,
  ServerStatusPage,
  LeaderboardsPage,
  WebStorePage,
  DownloadPage,
};

export interface PublicWebsiteRoutesProps {
  currentPath: string;
}

function safeDecodeUriSegment(segment: string): string {
  try {
    return decodeURIComponent(segment);
  } catch {
    return segment;
  }
}

export function PublicWebsiteRoutes({ currentPath }: PublicWebsiteRoutesProps): React.ReactElement {
  if (currentPath === '/' || currentPath === '') {
    return <HomePage />;
  }
  if (currentPath === '/news') {
    return <NewsPage />;
  }
  if (currentPath.startsWith('/news/')) {
    const slug = safeDecodeUriSegment(currentPath.slice('/news/'.length));
    return <NewsArticlePage slug={slug} />;
  }
  if (currentPath === '/world' || currentPath === '/atlas') {
    return <WorldAtlasPage />;
  }
  if (currentPath === '/armory') {
    return <ArmoryProfilePage />;
  }
  if (currentPath.startsWith('/armory/')) {
    const characterName = safeDecodeUriSegment(currentPath.slice('/armory/'.length));
    return <ArmoryProfilePage characterName={characterName} />;
  }
  if (currentPath === '/guides') {
    return <AboutAndGuidesPage />;
  }
  if (currentPath === '/media') {
    return <MediaGalleryPage />;
  }
  if (currentPath === '/status') {
    return <ServerStatusPage />;
  }
  if (currentPath === '/leaderboards') {
    return <LeaderboardsPage />;
  }
  if (currentPath === '/store') {
    return <WebStorePage />;
  }
  if (currentPath === '/download') {
    return <DownloadPage />;
  }

  return <HomePage />;
}
